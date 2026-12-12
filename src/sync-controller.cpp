/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "sync-controller.hpp"

#include <obs-module.h>
#include <util/bmem.h>
#include <plugin-support.h>

#include <QMetaObject>
#include <QTimer>

#include <algorithm>
#include <array>

namespace msync {

namespace {

/* Primary encoder readiness: STREAMING_STARTED is emitted from the output's
 * "start" signal, when its encoders are already running, so the first check
 * normally succeeds. The bounded retry only covers unusual output types. */
constexpr int kEncoderWaitIntervalMs = 250;
constexpr int kEncoderWaitAttempts = 40; // 10 s

/* Bounded verification after a start/stop request. libobs signals normally
 * settle the state first; these one-shot checks are a fallback and stop as
 * soon as the state is known. Total ~30 s. */
constexpr std::array<int, 7> kVerifyDelaysMs = {250, 500, 1000, 2000, 4000, 8000, 15000};

/* Stop is retried once if an output is still live after the first request
 * (e.g. a confirmation dialog was declined). Start is never retried. */
constexpr int kMaxStopAttempts = 2;

/* Reconnect signals after which an output is flagged (typically a rejected
 * stream key). Reconnecting itself is handled by libobs, never by us. */
constexpr int kRepeatedReconnects = 3;

bool IsTransitional(OutputState s)
{
	return s == OutputState::Starting || s == OutputState::Connecting || s == OutputState::Stopping;
}

bool IsBusy(OutputState s)
{
	return s == OutputState::Starting || s == OutputState::Connecting || s == OutputState::Live ||
	       s == OutputState::Reconnecting;
}

} // namespace

SyncController::SyncController()
{
	settings_.Load();
	obs_frontend_add_event_callback(&SyncController::FrontendEvent, this);
	obs_log(LOG_INFO, "loaded (version %s); sync %s, auto-start %s, auto-stop %s", PLUGIN_VERSION,
		Prefs().syncEnabled ? "on" : "off", Prefs().autoStart ? "on" : "off", Prefs().autoStop ? "on" : "off");
}

SyncController::~SyncController()
{
	obs_frontend_remove_event_callback(&SyncController::FrontendEvent, this);
	Shutdown();
	/* All live outputs were disconnected in Shutdown(); bindings can go. */
	bindings_.clear();
}

/* ------------------------------------------------------------------------ */
/* Frontend events (UI thread)                                               */
/* ------------------------------------------------------------------------ */

void SyncController::FrontendEvent(enum obs_frontend_event event, void *data)
{
	static_cast<SyncController *>(data)->OnFrontendEvent(event);
}

void SyncController::OnFrontendEvent(enum obs_frontend_event event)
{
	if (shutdown_)
		return;

	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		loaded_ = true;
		profile_ = CurrentProfile();
		/* Deferred: obs-websocket (and Aitum) handle this same event and
		 * only become ready after their callbacks have run. */
		QTimer::singleShot(0, this, [this]() {
			RefreshOutputs();
			if (IsUsable(availability_)) {
				aitumVersion_ = aitum::GetVersion();
				obs_log(LOG_INFO, "Aitum Multistream control interface found (version %s)",
					aitumVersion_.empty() ? "unknown" : aitumVersion_.c_str());
			}
		});
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGING:
		WarnActiveOutputsOnProfileChange();
		SaveSettings();
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED: {
		const std::string p = CurrentProfile();
		if (p != profile_) {
			ResetEntries();
			profile_ = p;
		}
		/* Deferred so Aitum has reloaded its per-profile outputs first. */
		QTimer::singleShot(0, this, [this]() { RefreshOutputs(); });
		break;
	}
	case OBS_FRONTEND_EVENT_PROFILE_RENAMED: {
		const std::string p = CurrentProfile();
		settings_.RenameProfile(profile_, p);
		profile_ = p;
		SaveSettings();
		break;
	}
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
		OnPrimaryStarting();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		OnPrimaryStarted();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
		OnPrimaryStopping(false);
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		OnPrimaryStopping(true);
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		Shutdown();
		break;
	default:
		break;
	}
}

/* ------------------------------------------------------------------------ */
/* Primary stream lifecycle                                                  */
/* ------------------------------------------------------------------------ */

void SyncController::OnPrimaryStarting()
{
	if (primaryActive_)
		return; // duplicate event

	primaryActive_ = true;
	primaryStarted_ = false;
	primaryReconnecting_ = false;
	stopHandled_ = false;
	NewGeneration();
	sessionError_.clear();
	for (auto &e : entries_) {
		e.requestedBySync = false;
		e.stopAttempts = 0;
		if (e.state == OutputState::Error) {
			e.state = OutputState::Offline;
			e.detail.clear();
		}
	}
	BindPrimary();
	obs_log(LOG_INFO, "%s", "primary stream starting");
	UpdateSession();
}

void SyncController::OnPrimaryStarted()
{
	if (!primaryActive_)
		OnPrimaryStarting(); // tolerate a missing STARTING event
	if (primaryStarted_)
		return; // duplicate event
	primaryStarted_ = true;
	obs_log(LOG_INFO, "%s", "primary stream started");

	if (!Prefs().syncEnabled || !Prefs().autoStart) {
		obs_log(LOG_INFO, "%s",
			Prefs().syncEnabled ? "automatic start is off; secondary outputs left unchanged"
					    : "synchronization is off; secondary outputs left unchanged");
		UpdateSession();
		return;
	}

	startPending_ = true;
	UpdateSession();
	WaitForPrimaryEncoder(generation_, 0);
}

bool SyncController::PrimaryEncoderReady() const
{
	obs_output_t *out = obs_frontend_get_streaming_output();
	if (!out)
		return false;
	bool ready = false;
	if (obs_output_active(out)) {
		/* Borrowed pointers; owned by the output. */
		obs_encoder_t *venc = obs_output_get_video_encoder(out);
		obs_encoder_t *aenc = obs_output_get_audio_encoder(out, 0);
		ready = venc && obs_encoder_active(venc) && (!aenc || obs_encoder_active(aenc));
	}
	obs_output_release(out);
	return ready;
}

void SyncController::WaitForPrimaryEncoder(uint64_t gen, int attempt)
{
	if (!IsCurrent(gen) || !startPending_)
		return;

	if (PrimaryEncoderReady()) {
		const int delay = Prefs().startDelaySeconds;
		if (delay > 0) {
			obs_log(LOG_INFO, "primary encoder active; starting secondary outputs in %d s", delay);
			QTimer::singleShot(delay * 1000, this, [this, gen]() { StartSelectedOutputs(gen); });
		} else {
			StartSelectedOutputs(gen);
		}
		return;
	}

	if (attempt >= kEncoderWaitAttempts) {
		startPending_ = false;
		sessionError_ = obs_module_text("Error.EncoderNotReady");
		obs_log(LOG_WARNING, "%s", "primary encoder did not become active; secondary outputs were not started");
		UpdateSession();
		return;
	}
	QTimer::singleShot(kEncoderWaitIntervalMs, this,
			   [this, gen, attempt]() { WaitForPrimaryEncoder(gen, attempt + 1); });
}

void SyncController::StartSelectedOutputs(uint64_t gen)
{
	if (!IsCurrent(gen) || !startPending_)
		return;
	startPending_ = false;
	if (!Prefs().syncEnabled || !Prefs().autoStart) {
		UpdateSession();
		return;
	}

	RefreshOutputs(); // current list + availability, UI thread
	if (!IsUsable(availability_)) {
		sessionError_ = AvailabilityText(availability_);
		obs_log(LOG_WARNING, "%s", "secondary outputs not started: Aitum Multistream is unavailable");
		UpdateSession();
		return;
	}

	int queued = 0;
	for (auto &e : entries_) {
		if (!IsSelected(e))
			continue;
		if (!e.listed) {
			e.state = OutputState::Missing;
			obs_log(LOG_WARNING, "selected output '%s' no longer exists in Aitum Multistream; skipped",
				e.name.c_str());
			continue;
		}
		/* An output still being stopped from a previous session gets a new
		 * start queued behind its stop (FIFO), so it comes back up. */
		if (e.state != OutputState::Stopping && IsOutputLiveNow(e)) {
			obs_log(LOG_INFO, "output '%s' is already live; left as is", e.name.c_str());
			continue;
		}
		QueueStart(e);
		queued++;
	}
	if (queued == 0)
		obs_log(LOG_INFO, "%s", "no secondary outputs to start");
	UpdateSession();
}

void SyncController::OnPrimaryStopping(bool stopped)
{
	if (primaryActive_) {
		primaryActive_ = false;
		primaryStarted_ = false;
		primaryReconnecting_ = false;
		NewGeneration(); // invalidates encoder waits, start delays, queued starts
		const size_t dropped = worker_.CancelPending();
		if (dropped)
			obs_log(LOG_INFO, "cancelled %zu pending start request(s)", dropped);
		UnbindPrimary();
	}
	obs_log(LOG_INFO, "primary stream %s", stopped ? "stopped" : "stopping");

	if (stopHandled_) {
		UpdateSession();
		return;
	}
	stopHandled_ = true;

	if (!Prefs().syncEnabled || !Prefs().autoStop) {
		CancelQueuedStarts();
		obs_log(LOG_INFO, "%s",
			Prefs().syncEnabled ? "automatic stop is off; secondary outputs left unchanged"
					    : "synchronization is off; secondary outputs left unchanged");
		UpdateSession();
		return;
	}

	if (!IsUsable(availability_))
		availability_ = aitum::ProbeModules();
	if (!IsUsable(availability_)) {
		CancelQueuedStarts();
		UpdateSession();
		return;
	}

	int queued = 0;
	for (auto &e : entries_) {
		const bool selected = IsSelected(e);
		bool shouldStop = e.requestedBySync;
		if (!shouldStop && selected && Prefs().stopManuallyStarted)
			shouldStop = IsBusy(e.state) || (e.listed && IsOutputLiveNow(e));
		if (shouldStop && e.listed) {
			QueueStop(e, 1);
			queued++;
		} else if (e.state == OutputState::Starting) {
			e.state = OutputState::Offline; // its start request was dropped
		}
	}
	if (queued == 0)
		obs_log(LOG_INFO, "%s", "no secondary outputs to stop");
	UpdateSession();
}

void SyncController::CancelQueuedStarts()
{
	worker_.CancelPending();
	for (auto &e : entries_) {
		/* A request already being delivered keeps its token so its result
		 * (and the output's real state) is still observed. */
		if (e.state == OutputState::Starting)
			e.state = OutputState::Offline;
	}
	startPending_ = false;
}

/* ------------------------------------------------------------------------ */
/* Requests to Aitum (worker thread) and their results (UI thread)           */
/* ------------------------------------------------------------------------ */

void SyncController::QueueStart(Entry &e)
{
	e.state = OutputState::Starting;
	e.requestedBySync = true;
	e.stopAttempts = 0;
	e.reconnects = 0;
	e.detail.clear();
	const uint64_t op = ++e.op;
	const uint64_t gen = generation_;
	const std::string name = e.name;

	obs_log(LOG_INFO, "requesting start of output '%s'", name.c_str());
	const bool posted = worker_.Post([this, gen, op, name]() {
		/* Re-check on the worker: the primary may have stopped meanwhile. */
		if (generationAtomic_.load() != gen)
			return; // the UI side already reset this entry
		VendorResult r = aitum::StartOutput(name);
		const bool ok = r.ok;
		const std::string err = r.error;
		QMetaObject::invokeMethod(
			this, [this, op, name, ok, err]() { OnStartResult(op, name, ok, err); },
			Qt::QueuedConnection);
	});
	if (!posted) {
		e.state = OutputState::Error;
		e.detail = "request could not be queued";
	}
}

void SyncController::QueueStop(Entry &e, int attempt)
{
	e.state = OutputState::Stopping;
	e.stopAttempts = attempt;
	const uint64_t op = ++e.op;
	const std::string name = e.name;

	obs_log(LOG_INFO, "requesting stop of output '%s'%s", name.c_str(), attempt > 1 ? " (retry)" : "");
	/* Stops are never generation-checked: they must always be delivered. */
	const bool posted = worker_.Post([this, op, name]() {
		VendorResult r = aitum::StopOutput(name);
		const bool ok = r.ok;
		const std::string err = r.error;
		QMetaObject::invokeMethod(
			this, [this, op, name, ok, err]() { OnStopResult(op, name, ok, err); },
			Qt::QueuedConnection);
	});
	if (!posted) {
		e.state = OutputState::Error;
		e.detail = "request could not be queued";
	}
}

void SyncController::OnStartResult(uint64_t op, const std::string &name, bool ok, const std::string &error)
{
	if (shutdown_)
		return;
	Entry *e = Find(name);
	if (!e || e->op != op)
		return; // superseded (e.g. a stop was queued after it)

	if (!ok) {
		e->state = OutputState::Error;
		e->detail = error;
		obs_log(LOG_WARNING, "Aitum Multistream could not start output '%s': %s", name.c_str(),
			error.c_str());
		UpdateSession();
		return;
	}
	/* Aitum queued its own start; the output object exists by the time this
	 * queued result runs, so bind its signals now. */
	if (e->state == OutputState::Starting || e->state == OutputState::Offline)
		e->state = OutputState::Connecting;
	obs_output_t *out = BindOutput(*e);
	obs_output_release(out);
	ScheduleVerify(name, op, 0);
	UpdateSession();
}

void SyncController::OnStopResult(uint64_t op, const std::string &name, bool ok, const std::string &error)
{
	if (shutdown_)
		return;
	Entry *e = Find(name);
	if (!e || e->op != op)
		return;

	if (!ok) {
		e->state = OutputState::Error;
		e->detail = error;
		obs_log(LOG_WARNING, "Aitum Multistream could not stop output '%s': %s", name.c_str(), error.c_str());
		UpdateSession();
		return;
	}
	ScheduleVerify(name, op, 0);
	UpdateSession();
}

void SyncController::ScheduleVerify(const std::string &name, uint64_t op, size_t step)
{
	if (step >= kVerifyDelaysMs.size())
		return;
	QTimer::singleShot(kVerifyDelaysMs[step], this, [this, name, op, step]() { Verify(name, op, step); });
}

void SyncController::Verify(const std::string &name, uint64_t op, size_t step)
{
	if (shutdown_)
		return;
	Entry *e = Find(name);
	if (!e || e->op != op)
		return; // settled by a signal or superseded

	obs_output_t *out = BindOutput(*e);
	const bool active = out && obs_output_active(out);
	const bool reconnecting = out && obs_output_reconnecting(out);
	obs_output_release(out);
	const bool last = step + 1 >= kVerifyDelaysMs.size();

	if (e->state == OutputState::Connecting || e->state == OutputState::Starting) {
		if (active) {
			e->state = reconnecting ? OutputState::Reconnecting : OutputState::Live;
			obs_log(LOG_INFO, "output '%s' is live", name.c_str());
			UpdateSession();
			return;
		}
		if (last) {
			e->state = OutputState::Error;
			e->detail = obs_module_text("Error.DidNotGoLive");
			obs_log(LOG_WARNING, "output '%s' did not go live; it was not restarted", name.c_str());
			UpdateSession();
			return;
		}
	} else if (e->state == OutputState::Stopping) {
		if (!active) {
			e->state = OutputState::Offline;
			e->requestedBySync = false;
			obs_log(LOG_INFO, "output '%s' stopped", name.c_str());
			UpdateSession();
			return;
		}
		if (last) {
			if (e->stopAttempts < kMaxStopAttempts) {
				QueueStop(*e, e->stopAttempts + 1);
			} else {
				e->state = OutputState::Error;
				e->detail = obs_module_text("Error.StillLive");
				obs_log(LOG_ERROR, "output '%s' is still live after %d stop requests; stop it in the "
						   "Aitum Multistream dock",
					name.c_str(), e->stopAttempts);
			}
			UpdateSession();
			return;
		}
	} else {
		return; // nothing pending
	}
	ScheduleVerify(name, op, step + 1);
}

/* ------------------------------------------------------------------------ */
/* libobs output observation (status only)                                   */
/* ------------------------------------------------------------------------ */

obs_output_t *SyncController::BindOutput(Entry &e)
{
	obs_output_t *out = aitum::ResolveOutput(e.name, e.vertical);
	if (!out)
		return nullptr;
	if (e.weak && obs_weak_output_references_output(e.weak, out))
		return out; // already observing this object

	UnbindOutput(e);
	auto binding = std::make_unique<SignalBinding>(SignalBinding{this, e.name, nextBindingId_++});
	SignalBinding *b = binding.get();
	bindings_.push_back(std::move(binding));

	signal_handler_t *sh = obs_output_get_signal_handler(out);
	signal_handler_connect(sh, "start", &SyncController::OnSecondaryStart, b);
	signal_handler_connect(sh, "stop", &SyncController::OnSecondaryStop, b);
	signal_handler_connect(sh, "reconnect", &SyncController::OnSecondaryReconnect, b);
	signal_handler_connect(sh, "reconnect_success", &SyncController::OnSecondaryReconnectSuccess, b);
	e.weak = obs_output_get_weak_output(out);
	e.bindingId = b->id;
	return out;
}

void SyncController::UnbindOutput(Entry &e)
{
	if (!e.weak)
		return;
	obs_output_t *old = obs_weak_output_get_output(e.weak);
	if (old) {
		SignalBinding *b = nullptr;
		for (auto &it : bindings_) {
			if (it->id == e.bindingId) {
				b = it.get();
				break;
			}
		}
		if (b) {
			/* Synchronized with in-flight callbacks by the signal mutex. */
			signal_handler_t *sh = obs_output_get_signal_handler(old);
			signal_handler_disconnect(sh, "start", &SyncController::OnSecondaryStart, b);
			signal_handler_disconnect(sh, "stop", &SyncController::OnSecondaryStop, b);
			signal_handler_disconnect(sh, "reconnect", &SyncController::OnSecondaryReconnect, b);
			signal_handler_disconnect(sh, "reconnect_success",
						  &SyncController::OnSecondaryReconnectSuccess, b);
		}
		obs_output_release(old);
	}
	obs_weak_output_release(e.weak);
	e.weak = nullptr;
	e.bindingId = 0;
	/* The binding object itself is kept until destruction: an output that is
	 * already being destroyed cannot be disconnected but may still signal. */
}

void SyncController::ReadStatusFromLibobs(Entry &e)
{
	if (IsTransitional(e.state))
		return; // a pending operation owns the state
	obs_output_t *out = BindOutput(e);
	const bool active = out && obs_output_active(out);
	const bool reconnecting = out && obs_output_reconnecting(out);
	obs_output_release(out);
	if (active)
		e.state = reconnecting ? OutputState::Reconnecting : OutputState::Live;
	else if (e.state != OutputState::Error)
		e.state = OutputState::Offline;
}

bool SyncController::IsOutputLiveNow(Entry &e)
{
	obs_output_t *out = BindOutput(e);
	const bool active = out && obs_output_active(out);
	obs_output_release(out);
	return active;
}

void SyncController::PostSecondarySignal(void *data, SignalKind kind, long long code)
{
	/* libobs output thread: copy what we need and hand over to the UI thread.
	 * `owner` is alive: it disconnects every live output before destruction. */
	auto *b = static_cast<SignalBinding *>(data);
	SyncController *owner = b->owner;
	const std::string name = b->name;
	const uint64_t id = b->id;
	QMetaObject::invokeMethod(
		owner, [owner, name, id, kind, code]() { owner->HandleSecondarySignal(name, id, kind, code); },
		Qt::QueuedConnection);
}

void SyncController::OnSecondaryStart(void *data, calldata_t *)
{
	PostSecondarySignal(data, SignalKind::Start, 0);
}

void SyncController::OnSecondaryStop(void *data, calldata_t *cd)
{
	PostSecondarySignal(data, SignalKind::Stop, calldata_int(cd, "code"));
}

void SyncController::OnSecondaryReconnect(void *data, calldata_t *)
{
	PostSecondarySignal(data, SignalKind::Reconnect, 0);
}

void SyncController::OnSecondaryReconnectSuccess(void *data, calldata_t *)
{
	PostSecondarySignal(data, SignalKind::ReconnectSuccess, 0);
}

void SyncController::HandleSecondarySignal(const std::string &name, uint64_t bindingId, SignalKind kind,
					   long long code)
{
	if (shutdown_)
		return;
	Entry *e = Find(name);
	if (!e || e->bindingId != bindingId)
		return; // stale object

	switch (kind) {
	case SignalKind::Start:
		if (e->state != OutputState::Stopping) {
			e->state = OutputState::Live;
			e->detail.clear();
			++e->op; // settles any pending start verification
			obs_log(LOG_INFO, "output '%s' is live", name.c_str());
		}
		break;
	case SignalKind::Reconnect:
		if (e->state != OutputState::Stopping) {
			e->state = OutputState::Reconnecting;
			e->reconnects++;
			obs_log(LOG_WARNING, "output '%s' is reconnecting (handled by OBS/Aitum)", name.c_str());
			if (e->reconnects >= kRepeatedReconnects) {
				e->detail = obs_module_text("Error.RepeatedReconnects");
				if (e->reconnects == kRepeatedReconnects)
					obs_log(LOG_WARNING,
						"output '%s' keeps reconnecting; check its server and stream key in "
						"Aitum Multistream",
						name.c_str());
			}
		}
		break;
	case SignalKind::ReconnectSuccess:
		if (e->state == OutputState::Reconnecting) {
			e->state = OutputState::Live;
			obs_log(LOG_INFO, "output '%s' reconnected", name.c_str());
		}
		break;
	case SignalKind::Stop:
		if (e->state == OutputState::Starting) {
			/* A start request is still being delivered: this stop belongs to
			 * the previous output object (Aitum force-stops and replaces it
			 * when restarting). The new object is bound when the request
			 * completes. */
			return;
		}
		if (code == OBS_OUTPUT_SUCCESS || e->state == OutputState::Stopping) {
			e->state = OutputState::Offline;
			e->detail.clear();
			obs_log(LOG_INFO, "output '%s' stopped", name.c_str());
		} else {
			/* Never restarted automatically: avoids start/stop loops. */
			e->state = OutputState::Error;
			e->detail = OutputStopCodeText(code);
			obs_log(LOG_WARNING, "output '%s' stopped: %s; it was not restarted. The primary stream is "
					     "not affected",
				name.c_str(), OutputStopCodeText(code));
		}
		e->requestedBySync = false;
		++e->op; // settles any pending verification
		break;
	}
	UpdateSession();
}

/* ------------------------------------------------------------------------ */
/* Primary output observation (reconnect state only)                         */
/* ------------------------------------------------------------------------ */

void SyncController::BindPrimary()
{
	UnbindPrimary();
	obs_output_t *out = obs_frontend_get_streaming_output();
	if (!out)
		return;
	signal_handler_t *sh = obs_output_get_signal_handler(out);
	signal_handler_connect(sh, "reconnect", &SyncController::OnPrimaryReconnect, this);
	signal_handler_connect(sh, "reconnect_success", &SyncController::OnPrimaryReconnectSuccess, this);
	primaryWeak_ = obs_output_get_weak_output(out);
	obs_output_release(out);
}

void SyncController::UnbindPrimary()
{
	if (!primaryWeak_)
		return;
	obs_output_t *out = obs_weak_output_get_output(primaryWeak_);
	if (out) {
		signal_handler_t *sh = obs_output_get_signal_handler(out);
		signal_handler_disconnect(sh, "reconnect", &SyncController::OnPrimaryReconnect, this);
		signal_handler_disconnect(sh, "reconnect_success", &SyncController::OnPrimaryReconnectSuccess, this);
		obs_output_release(out);
	}
	obs_weak_output_release(primaryWeak_);
	primaryWeak_ = nullptr;
}

void SyncController::OnPrimaryReconnect(void *data, calldata_t *)
{
	auto *self = static_cast<SyncController *>(data);
	QMetaObject::invokeMethod(
		self,
		[self]() {
			if (self->shutdown_ || !self->primaryActive_)
				return;
			self->primaryReconnecting_ = true;
			obs_log(LOG_WARNING, "%s",
				"primary stream is reconnecting; secondary outputs are left running");
			self->UpdateSession();
		},
		Qt::QueuedConnection);
}

void SyncController::OnPrimaryReconnectSuccess(void *data, calldata_t *)
{
	auto *self = static_cast<SyncController *>(data);
	QMetaObject::invokeMethod(
		self,
		[self]() {
			if (self->shutdown_ || !self->primaryActive_)
				return;
			self->primaryReconnecting_ = false;
			obs_log(LOG_INFO, "%s", "primary stream reconnected");
			self->UpdateSession();
		},
		Qt::QueuedConnection);
}

/* ------------------------------------------------------------------------ */
/* Output list                                                               */
/* ------------------------------------------------------------------------ */

void SyncController::RefreshOutputs(bool userInitiated)
{
	if (shutdown_)
		return;
	if (!loaded_) {
		availability_ = Availability::NotChecked;
		emit Changed();
		return;
	}

	const Availability before = availability_;
	availability_ = aitum::ProbeModules();
	if (IsUsable(availability_)) {
		std::vector<DiscoveredOutput> list;
		std::string error;
		unsigned int status = 0;
		if (aitum::GetOutputs(list, error, status)) {
			MergeOutputList(list);
		} else if (status == aitum::kStatusResourceNotFound) {
			availability_ = obs_get_module(aitum::kConflictModuleName) ? Availability::AitumBlocked
										    : Availability::VendorMissing;
		} else {
			availability_ = Availability::WebSocketNotReady;
		}
	}

	if (!IsUsable(availability_)) {
		/* Keep entries (and selections) but show them as unavailable. */
		for (auto &e : entries_) {
			e.listed = false;
			if (!IsTransitional(e.state))
				e.state = OutputState::Missing;
		}
		const std::set<std::string> selected = settings_.SelectedFor(profile_);
		for (const auto &name : selected) {
			if (!Find(name)) {
				Entry e;
				e.name = name;
				e.state = OutputState::Missing;
				entries_.push_back(std::move(e));
			}
		}
	}

	if (availability_ != before) {
		if (IsUsable(availability_))
			obs_log(LOG_INFO, "%s", "Aitum Multistream is available");
		else
			obs_log(LOG_WARNING, "Aitum Multistream unavailable: %s", AvailabilityText(availability_));
	}

	if (userInitiated && !primaryActive_) {
		sessionError_.clear();
		for (auto &e : entries_) {
			if (e.state == OutputState::Error) {
				e.state = OutputState::Offline;
				e.detail.clear();
			}
		}
	}

	for (auto &e : entries_) {
		if (e.listed)
			ReadStatusFromLibobs(e);
	}
	UpdateSession();
}

void SyncController::MergeOutputList(const std::vector<DiscoveredOutput> &list)
{
	std::vector<Entry> merged;
	merged.reserve(list.size() + entries_.size());

	for (const auto &d : list) {
		if (std::any_of(merged.begin(), merged.end(), [&](const Entry &m) { return m.name == d.name; }))
			continue; // Aitum names are unique per canvas; ignore duplicates
		auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry &e) { return e.name == d.name; });
		Entry e;
		if (it != entries_.end()) {
			e = std::move(*it);
			entries_.erase(it);
			if (e.vertical != d.vertical)
				UnbindOutput(e);
		} else {
			e.name = d.name;
			e.state = OutputState::Offline;
		}
		e.vertical = d.vertical;
		e.listed = true;
		if (e.state == OutputState::Missing || e.state == OutputState::Unknown)
			e.state = OutputState::Offline;
		merged.push_back(std::move(e));
	}

	/* Entries that disappeared from Aitum. Selected ones stay visible as
	 * "missing" so the user notices; the rest are dropped. */
	for (auto &e : entries_) {
		if (IsSelected(e) || IsTransitional(e.state)) {
			e.listed = false;
			if (!IsTransitional(e.state))
				e.state = OutputState::Missing;
			merged.push_back(std::move(e));
		} else {
			UnbindOutput(e);
		}
	}
	entries_ = std::move(merged);

	const std::set<std::string> selected = settings_.SelectedFor(profile_);
	for (const auto &name : selected) {
		if (!Find(name)) {
			Entry e;
			e.name = name;
			e.state = OutputState::Missing;
			entries_.push_back(std::move(e));
		}
	}
}

void SyncController::WarnActiveOutputsOnProfileChange()
{
	/* Verified in Aitum Multistream 1.0.10: outputs are per profile, and an
	 * output still active during a profile switch keeps running without a
	 * dock button (it cannot be stopped from Aitum's dock any more), and its
	 * later "stop" callback touches that deleted button. Nothing here can
	 * veto the switch, so make the situation visible. */
	for (auto &e : entries_) {
		if (!e.listed)
			continue;
		if (IsTransitional(e.state) || IsOutputLiveNow(e)) {
			obs_log(LOG_WARNING,
				"Aitum Multistream output '%s' is still active while the OBS profile changes. "
				"Aitum Multistream can no longer stop it from its dock, and it may destabilize "
				"OBS when it stops. Stop all Aitum outputs before switching profiles.",
				e.name.c_str());
		}
	}
}

void SyncController::ResetEntries()
{
	NewGeneration();
	CancelQueuedStarts();
	for (auto &e : entries_)
		UnbindOutput(e);
	entries_.clear();
}

SyncController::Entry *SyncController::Find(const std::string &name)
{
	for (auto &e : entries_) {
		if (e.name == name)
			return &e;
	}
	return nullptr;
}

bool SyncController::IsSelected(const Entry &e) const
{
	return settings_.IsSelected(profile_, e.name);
}

std::vector<SyncController::OutputView> SyncController::Outputs() const
{
	std::vector<OutputView> out;
	out.reserve(entries_.size());
	for (const auto &e : entries_) {
		OutputView v;
		v.name = e.name;
		v.vertical = e.vertical;
		v.selected = IsSelected(e);
		v.state = e.state;
		v.detail = e.detail;
		out.push_back(std::move(v));
	}
	return out;
}

/* ------------------------------------------------------------------------ */
/* Preferences (UI thread)                                                   */
/* ------------------------------------------------------------------------ */

void SyncController::SetSyncEnabled(bool enabled)
{
	if (Prefs().syncEnabled == enabled)
		return;
	settings_.Prefs().syncEnabled = enabled;
	SaveSettings();
	obs_log(LOG_INFO, "synchronization %s", enabled ? "enabled" : "disabled");
	if (!enabled) {
		/* Cancel what has not been sent; never start or stop anything here.
		 * Enabling sync while live does not start outputs either. */
		NewGeneration();
		CancelQueuedStarts();
	}
	UpdateSession();
}

void SyncController::SetAutoStart(bool enabled)
{
	if (Prefs().autoStart == enabled)
		return;
	settings_.Prefs().autoStart = enabled;
	SaveSettings();
	obs_log(LOG_INFO, "automatic start %s", enabled ? "enabled" : "disabled");
	if (!enabled) {
		NewGeneration();
		CancelQueuedStarts();
	}
	UpdateSession();
}

void SyncController::SetAutoStop(bool enabled)
{
	if (Prefs().autoStop == enabled)
		return;
	settings_.Prefs().autoStop = enabled;
	SaveSettings();
	obs_log(LOG_INFO, "automatic stop %s", enabled ? "enabled" : "disabled");
	UpdateSession();
}

void SyncController::SetAdvanced(int startDelaySeconds, bool stopManuallyStarted, bool verbose)
{
	auto &p = settings_.Prefs();
	p.startDelaySeconds = std::clamp(startDelaySeconds, 0, SyncSettings::kMaxStartDelaySeconds);
	p.stopManuallyStarted = stopManuallyStarted;
	p.verboseLogging = verbose;
	SaveSettings();
	UpdateSession();
}

void SyncController::SetOutputSelected(const std::string &name, bool selected)
{
	if (profile_.empty())
		profile_ = CurrentProfile();
	settings_.SetSelected(profile_, name, selected);
	SaveSettings();
	Entry *e = Find(name);
	if (e && !selected) {
		/* An output the user deselects becomes independent immediately. */
		e->requestedBySync = false;
		if (e->state == OutputState::Missing)
			entries_.erase(entries_.begin() + (e - entries_.data()));
	}
	if (Prefs().verboseLogging)
		obs_log(LOG_INFO, "output '%s' %s", name.c_str(), selected ? "selected" : "deselected");
	emit Changed();
}

void SyncController::SaveSettings()
{
	settings_.Save();
}

/* ------------------------------------------------------------------------ */
/* Session state                                                             */
/* ------------------------------------------------------------------------ */

bool SyncController::IsCurrent(uint64_t gen) const
{
	return !shutdown_ && primaryActive_ && gen == generation_;
}

void SyncController::NewGeneration()
{
	++generation_;
	generationAtomic_.store(generation_);
	startPending_ = false;
}

void SyncController::UpdateSession()
{
	bool anyStopping = false, anyConnecting = false, anyReconnecting = false, anyError = false;
	for (const auto &e : entries_) {
		switch (e.state) {
		case OutputState::Stopping:
			anyStopping = true;
			break;
		case OutputState::Starting:
		case OutputState::Connecting:
			anyConnecting = true;
			break;
		case OutputState::Reconnecting:
			anyReconnecting = true;
			break;
		case OutputState::Error:
			anyError = true;
			break;
		default:
			break;
		}
	}

	SessionState s;
	if (!primaryActive_) {
		if (anyStopping)
			s = SessionState::Stopping;
		else if (!sessionError_.empty() || anyError)
			s = SessionState::Error;
		else
			s = SessionState::Offline;
	} else if (!primaryStarted_ || startPending_) {
		s = SessionState::Starting;
	} else if (primaryReconnecting_ || anyReconnecting) {
		s = SessionState::Reconnecting;
	} else if (anyConnecting || anyStopping) {
		s = SessionState::Connecting;
	} else if (!sessionError_.empty() || anyError) {
		s = SessionState::Error;
	} else {
		s = SessionState::Live;
	}

	if (s != state_) {
		obs_log(LOG_INFO, "sync state: %s -> %s", SessionStateId(state_), SessionStateId(s));
		state_ = s;
	}
	emit Changed();
}

QString SyncController::StatusMessage() const
{
	if (!IsUsable(availability_))
		return QString::fromUtf8(AvailabilityText(availability_));
	if (!sessionError_.empty())
		return QString::fromStdString(sessionError_);
	int errors = 0;
	for (const auto &e : entries_)
		errors += e.state == OutputState::Error ? 1 : 0;
	if (errors > 0)
		return QString::fromUtf8(obs_module_text("Status.OutputErrors")).arg(errors);
	if (!Prefs().syncEnabled)
		return QString::fromUtf8(obs_module_text("Status.SyncOff"));
	return QString();
}

void SyncController::Shutdown()
{
	if (shutdown_)
		return;
	/* Mark first: events processed while the worker drains are ignored. */
	shutdown_ = true;
	++generation_;
	generationAtomic_.store(generation_);
	worker_.Shutdown();
	UnbindPrimary();
	for (auto &e : entries_)
		UnbindOutput(e);
	settings_.Save();
	obs_log(LOG_INFO, "%s", "shut down");
}

std::string SyncController::CurrentProfile()
{
	char *p = obs_frontend_get_current_profile();
	std::string s = p ? p : "";
	bfree(p);
	return s;
}

} // namespace msync
