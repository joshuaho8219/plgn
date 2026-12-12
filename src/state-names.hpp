/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

namespace msync {

/* Overall synchronization session, driven by the primary (built-in) stream. */
enum class SessionState {
	Offline,      // primary stream not active
	Starting,     // primary stream is starting; waiting for its encoder
	Connecting,   // primary live; secondary start requests in progress
	Live,         // primary live; every requested secondary output settled live
	Reconnecting, // primary (or a synchronized output) is reconnecting
	Stopping,     // primary stopped; secondary stop requests in progress
	Error,        // something needs attention (primary stream unaffected)
};

/* One Aitum Multistream output. */
enum class OutputState {
	Unknown,      // not resolvable (never started in this OBS session)
	Offline,
	Starting,     // start request queued / being delivered to Aitum
	Connecting,   // Aitum accepted the request; waiting for the output to go live
	Live,
	Reconnecting,
	Stopping,     // stop request queued / being delivered; waiting for stop
	Error,
	Missing,      // selected, but no longer listed by Aitum for this profile
};

const char *SessionStateText(SessionState s);   // localized, for UI
const char *SessionStateId(SessionState s);     // stable English, for logs
const char *OutputStateText(OutputState s);     // localized, for UI
const char *OutputStateId(OutputState s);       // stable English, for logs
const char *OutputStopCodeText(long long code); // stable English, non-sensitive

} // namespace msync
