/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "aitum-client.hpp"
#include "request-worker.hpp"
#include "state-names.hpp"
#include "sync-settings.hpp"

#include <obs.h>
#include <obs-frontend-api.h>

#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace msync {

/*
 * Event-driven synchronization of Aitum Multistream outputs with OBS's
 * built-in stream.
 *
 * Every member is used on the Qt UI thread only, except where noted. The only
 * other threads involved are:
 *   - RequestWorker's on-demand thread, which performs Aitum's blocking
 *     start_output/stop_output calls and posts results back here;
 *   - libobs output threads, whose signal callbacks only post events here.
 *
 * Inputs:  OBS frontend events (STREAMING_STARTING/STARTED/STOPPING/STOPPED,
 *          profile and exit events), libobs output signals (start, stop,
 *          reconnect, reconnect_success) and dock actions.
 * Outputs: Aitum vendor requests (never more than one per output per
 *          transition, bounded retries for stop only), log lines, Changed().
 *
 * There is no periodic polling. Short, bounded single-shot timers are used
 * only while a transition is in progress.
 */
class SyncController : public QObject {
	Q_OBJECT

public:
	struct OutputView {
		std::string name;
		bool vertical = false;
		bool selected = false;
		OutputState state = OutputState::Unknown;
		std::string detail;
	};

	SyncController();
	~SyncController() override;

	const Preferences &Prefs() const { return settings_.Prefs(); }
	void SetSyncEnabled(bool enabled);
	void SetAutoStart(bool enabled);
	void SetAutoStop(bool enabled);
	void SetAdvanced(int startDelaySeconds, bool stopManuallyStarted, bool verbose);
	void SetOutputSelected(const std::string &name, bool selected);
	void RefreshOutputs(bool userInitiated = false);

	std::vector<OutputView> Outputs() const;
	SessionState State() const { return state_; }
	QString StatusMessage() const;
	bool PrimaryActive() const { return primaryActive_; }

signals:
	void Changed();

private:
	enum class SignalKind { Start, Stop, Reconnect, ReconnectSuccess };

	struct SignalBinding {
		SyncController *owner;
		std::string name;
		uint64_t id;
	};

	struct Entry {
		std::string name;
		bool vertical = false;
		bool listed = false;          // present in Aitum's latest output list
		OutputState state = OutputState::Unknown;
		bool requestedBySync = false; // started by this plugin in this session
		int stopAttempts = 0;
		int reconnects = 0;           // reconnect signals since the last start
		uint64_t op = 0;              // token of the latest start/stop operation
		std::string detail;
		obs_weak_output_t *weak = nullptr; // libobs output being observed
		uint64_t bindingId = 0;
	};

	static void FrontendEvent(enum obs_frontend_event event, void *data);
	void OnFrontendEvent(enum obs_frontend_event event);

	void OnPrimaryStarting();
	void OnPrimaryStarted();
	void OnPrimaryStopping(bool stopped);
	void WaitForPrimaryEncoder(uint64_t gen, int attempt);
	void StartSelectedOutputs(uint64_t gen);
	bool PrimaryEncoderReady() const;

	void QueueStart(Entry &e);
	void QueueStop(Entry &e, int attempt);
	void OnStartResult(uint64_t op, const std::string &name, bool ok, const std::string &error);
	void OnStopResult(uint64_t op, const std::string &name, bool ok, const std::string &error);
	void ScheduleVerify(const std::string &name, uint64_t op, size_t step);
	void Verify(const std::string &name, uint64_t op, size_t step);

	obs_output_t *BindOutput(Entry &e);
	void UnbindOutput(Entry &e);
	void ReadStatusFromLibobs(Entry &e);
	bool IsOutputLiveNow(Entry &e);
	static void OnSecondaryStart(void *data, calldata_t *cd);
	static void OnSecondaryStop(void *data, calldata_t *cd);
	static void OnSecondaryReconnect(void *data, calldata_t *cd);
	static void OnSecondaryReconnectSuccess(void *data, calldata_t *cd);
	static void PostSecondarySignal(void *data, SignalKind kind, long long code);
	void HandleSecondarySignal(const std::string &name, uint64_t bindingId, SignalKind kind, long long code);

	void BindPrimary();
	void UnbindPrimary();
	static void OnPrimaryReconnect(void *data, calldata_t *cd);
	static void OnPrimaryReconnectSuccess(void *data, calldata_t *cd);

	void WarnActiveOutputsOnProfileChange();
	void MergeOutputList(const std::vector<DiscoveredOutput> &list);
	void ResetEntries();
	Entry *Find(const std::string &name);
	bool IsSelected(const Entry &e) const;
	bool IsCurrent(uint64_t gen) const;
	void NewGeneration();
	void CancelQueuedStarts();
	void UpdateSession();
	void Shutdown();
	void SaveSettings();
	static std::string CurrentProfile();

	SyncSettings settings_;
	RequestWorker worker_;
	std::vector<Entry> entries_;
	std::vector<std::unique_ptr<SignalBinding>> bindings_; // freed in destructor
	uint64_t nextBindingId_ = 1;

	std::string profile_;
	Availability availability_ = Availability::NotChecked;
	std::string aitumVersion_;
	SessionState state_ = SessionState::Offline;
	std::string sessionError_; // localized, non-sensitive

	bool loaded_ = false;
	bool shutdown_ = false;
	bool primaryActive_ = false;   // between STARTING and STOPPING/STOPPED
	bool primaryStarted_ = false;  // STARTED received for this session
	bool primaryReconnecting_ = false;
	bool startPending_ = false;    // waiting for encoder / start delay
	bool stopHandled_ = false;     // secondary stop already issued this session

	uint64_t generation_ = 0;                 // session/cancellation token
	std::atomic<uint64_t> generationAtomic_{0}; // read by the worker thread
	obs_weak_output_t *primaryWeak_ = nullptr;
};

} // namespace msync
