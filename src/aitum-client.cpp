/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "aitum-client.hpp"

#include <obs-module.h>
#include <util/bmem.h>
#include <util/dstr.h>

#include <assert.h>

/* The official header keeps a per-translation-unit cached proc handler, so it
 * is included in exactly one .cpp file. */
#include <obs-websocket-api.h>

#include <utility>

namespace msync {

/* obs-websocket RequestStatus::Success (see obs-websocket
 * src/requesthandler/types/RequestStatus.h). */
static constexpr unsigned int kRequestStatusSuccess = 100;

VendorResult::VendorResult(VendorResult &&other) noexcept
	: ok(other.ok),
	  statusCode(other.statusCode),
	  error(std::move(other.error)),
	  response(other.response)
{
	other.response = nullptr;
}

VendorResult &VendorResult::operator=(VendorResult &&other) noexcept
{
	if (this != &other) {
		obs_data_release(response);
		ok = other.ok;
		statusCode = other.statusCode;
		error = std::move(other.error);
		response = other.response;
		other.response = nullptr;
	}
	return *this;
}

VendorResult::~VendorResult()
{
	obs_data_release(response);
}

bool IsUsable(Availability a)
{
	return a == Availability::Ready;
}

const char *AvailabilityText(Availability a)
{
	switch (a) {
	case Availability::NotChecked:
		return obs_module_text("Status.Waiting");
	case Availability::Ready:
		return "";
	case Availability::WebSocketUnavailable:
		return obs_module_text("Status.WebSocketUnavailable");
	case Availability::WebSocketNotReady:
		return obs_module_text("Status.WebSocketNotReady");
	case Availability::AitumMissing:
		return obs_module_text("Status.AitumMissing");
	case Availability::AitumDisabled:
		return obs_module_text("Status.AitumDisabled");
	case Availability::AitumBlocked:
		return obs_module_text("Status.AitumBlocked");
	case Availability::VendorMissing:
		return obs_module_text("Status.VendorMissing");
	}
	return "";
}

namespace aitum {

Availability ProbeModules()
{
	if (!obs_get_module(kWebSocketModuleName))
		return Availability::WebSocketUnavailable;

	if (!obs_get_module(kModuleName)) {
		if (obs_get_disabled_module(kModuleName))
			return Availability::AitumDisabled;
		return Availability::AitumMissing;
	}

	/* Called on the UI thread first, which caches the proc handler pointer
	 * inside the obs-websocket header before any worker call can happen. */
	if (obs_websocket_get_api_version() == 0)
		return Availability::WebSocketUnavailable;

	return Availability::Ready;
}

VendorResult Call(const char *requestType, const char *outputName)
{
	VendorResult result;

	obs_data_t *request = obs_data_create();
	obs_data_t *inner = obs_data_create();
	obs_data_set_string(request, "vendorName", kVendorName);
	obs_data_set_string(request, "requestType", requestType);
	if (outputName)
		obs_data_set_string(inner, "name", outputName);
	obs_data_set_obj(request, "requestData", inner);
	obs_data_release(inner);

	struct obs_websocket_request_response *resp = obs_websocket_call_request("CallVendorRequest", request);
	obs_data_release(request);

	if (!resp) {
		/* call_request fails before FINISHED_LOADING or if obs-websocket is
		 * unavailable. */
		result.error = "obs-websocket in-process API unavailable";
		return result;
	}

	result.statusCode = resp->status_code;
	if (resp->status_code != kRequestStatusSuccess) {
		/* Comments are fixed strings from obs-websocket (e.g. "No vendor was
		 * found by that name."), safe to log. */
		result.error = resp->comment ? resp->comment : "vendor request failed";
		obs_websocket_request_response_free(resp);
		return result;
	}

	if (resp->response_data) {
		obs_data_t *outer = obs_data_create_from_json(resp->response_data);
		if (outer) {
			result.response = obs_data_get_obj(outer, "responseData");
			obs_data_release(outer);
		}
	}
	obs_websocket_request_response_free(resp);

	if (!result.response) {
		result.error = "malformed vendor response";
		return result;
	}

	/* Aitum sets "success" on every response and "error" on failures
	 * ("Missing name", "Output not found"). */
	result.ok = obs_data_get_bool(result.response, "success");
	if (!result.ok) {
		const char *err = obs_data_get_string(result.response, "error");
		result.error = (err && *err) ? err : "request rejected by Aitum Multistream";
	}
	return result;
}

bool GetOutputs(std::vector<DiscoveredOutput> &out, std::string &error, unsigned int &statusCode)
{
	out.clear();
	VendorResult r = Call("get_outputs");
	statusCode = r.statusCode;
	if (!r.ok) {
		error = r.error;
		return false;
	}

	obs_data_array_t *arr = obs_data_get_array(r.response, "outputs");
	const size_t count = obs_data_array_count(arr);
	out.reserve(count);
	for (size_t i = 0; i < count; i++) {
		obs_data_t *item = obs_data_array_item(arr, i);
		if (!item)
			continue;
		const char *name = obs_data_get_string(item, "name");
		if (name && *name) {
			DiscoveredOutput d;
			d.name = name;
			d.vertical = obs_data_get_bool(item, "vertical");
			out.push_back(std::move(d));
		}
		obs_data_release(item);
	}
	obs_data_array_release(arr);
	return true;
}

std::string GetVersion()
{
	VendorResult r = Call("version");
	if (!r.ok)
		return std::string();
	const char *v = obs_data_get_string(r.response, "version");
	return v ? std::string(v) : std::string();
}

VendorResult StartOutput(const std::string &name)
{
	return Call("start_output", name.c_str());
}

VendorResult StopOutput(const std::string &name)
{
	return Call("stop_output", name.c_str());
}

obs_output_t *ResolveOutput(const std::string &name, bool vertical)
{
	if (name.empty())
		return nullptr;

	if (!vertical) {
		std::string objectName = kOutputObjectPrefix;
		objectName += name;
		return obs_get_output_by_name(objectName.c_str());
	}

	/* Aitum Vertical returns an already-referenced output (Aitum Multistream
	 * releases it after use), or reports failure if the proc is absent. */
	proc_handler_t *ph = obs_get_proc_handler();
	if (!ph)
		return nullptr;
	calldata_t cd = {0};
	calldata_set_string(&cd, "name", name.c_str());
	obs_output_t *output = nullptr;
	if (proc_handler_call(ph, kVerticalGetOutputProc, &cd))
		output = (obs_output_t *)calldata_ptr(&cd, "output");
	calldata_free(&cd);
	return output;
}

} // namespace aitum
} // namespace msync
