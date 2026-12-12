/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <obs.h>

#include <string>
#include <vector>

namespace msync {

/*
 * Thin, read-mostly wrapper around the only control interface that Aitum
 * Multistream 1.0.10 exposes to other software: its obs-websocket *vendor*
 * requests ("aitum-multistream": version, get_outputs, start_output,
 * stop_output).
 *
 * The requests are invoked IN-PROCESS through obs-websocket's official plugin
 * API (proc handler "call_request" -> CallVendorRequest). No socket is opened,
 * no password is needed and the WebSocket server may stay disabled.
 *
 * Threading rules verified against Aitum Multistream 1.0.10 source:
 *   - start_output / stop_output marshal onto the Qt UI thread with
 *     Qt::BlockingQueuedConnection. Calling them FROM the UI thread would
 *     deadlock, so they must only be called from RequestWorker.
 *   - get_outputs reads Aitum's profile configuration without locking, while
 *     Aitum mutates it on the UI thread. It must only be called FROM the UI
 *     thread.
 *   - version has no requirements; it is called on the UI thread.
 *
 * Status of a running Aitum output is read from libobs (obs_output_active and
 * output signals). This class never touches services, stream keys or any
 * Aitum configuration file.
 */

enum class Availability {
	NotChecked,
	Ready,
	WebSocketUnavailable, // obs-websocket module missing / disabled
	WebSocketNotReady,    // obs-websocket loaded but not ready yet
	AitumMissing,         // aitum-multistream module not installed
	AitumDisabled,        // installed but disabled in OBS's plugin manager
	AitumBlocked,         // Aitum refused to load (Aitum Stream Suite installed)
	VendorMissing,        // module loaded but vendor not registered
};

struct VendorResult {
	bool ok = false;
	unsigned int statusCode = 0; // obs-websocket RequestStatus; 0 = API unavailable
	std::string error;           // short, non-sensitive description
	obs_data_t *response = nullptr; // "responseData" object, owned (may be null)

	VendorResult() = default;
	VendorResult(const VendorResult &) = delete;
	VendorResult &operator=(const VendorResult &) = delete;
	VendorResult(VendorResult &&other) noexcept;
	VendorResult &operator=(VendorResult &&other) noexcept;
	~VendorResult();
};

struct DiscoveredOutput {
	std::string name;
	bool vertical = false;
};

namespace aitum {

constexpr const char *kVendorName = "aitum-multistream";
constexpr const char *kModuleName = "aitum-multistream";
constexpr const char *kConflictModuleName = "aitum-stream-suite";
constexpr const char *kWebSocketModuleName = "obs-websocket";
/* Naming used by Aitum Multistream 1.0.10 for main-canvas output objects
 * (multistream.cpp, MultistreamDock::StartOutput). Used ONLY to read status. */
constexpr const char *kOutputObjectPrefix = "aitum_multi_output_";
/* Proc published by Aitum Vertical for vertical-canvas outputs. Status only. */
constexpr const char *kVerticalGetOutputProc = "aitum_vertical_get_stream_output";

/* Module-level presence checks. UI thread. */
Availability ProbeModules();

/* Generic vendor call. Thread rules above apply to the request type. */
VendorResult Call(const char *requestType, const char *outputName = nullptr);

/* UI thread only. */
bool GetOutputs(std::vector<DiscoveredOutput> &out, std::string &error, unsigned int &statusCode);

/* obs-websocket RequestStatus::ResourceNotFound: returned when no vendor with
 * our name is registered. */
constexpr unsigned int kStatusResourceNotFound = 600;
/* UI thread only. Empty string on failure. */
std::string GetVersion();

/* Worker thread only (never the UI thread). */
VendorResult StartOutput(const std::string &name);
VendorResult StopOutput(const std::string &name);

/* Returns a NEW strong reference to the libobs output that Aitum currently
 * uses for `name`, or nullptr. Caller must obs_output_release(). UI thread. */
obs_output_t *ResolveOutput(const std::string &name, bool vertical);

} // namespace aitum

const char *AvailabilityText(Availability a); // localized
bool IsUsable(Availability a);

} // namespace msync
