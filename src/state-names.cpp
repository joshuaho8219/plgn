/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "state-names.hpp"

#include <obs-module.h>

namespace msync {

const char *SessionStateId(SessionState s)
{
	switch (s) {
	case SessionState::Offline:
		return "Offline";
	case SessionState::Starting:
		return "Starting";
	case SessionState::Connecting:
		return "Connecting";
	case SessionState::Live:
		return "Live";
	case SessionState::Reconnecting:
		return "Reconnecting";
	case SessionState::Stopping:
		return "Stopping";
	case SessionState::Error:
		return "Error";
	}
	return "?";
}

const char *SessionStateText(SessionState s)
{
	switch (s) {
	case SessionState::Offline:
		return obs_module_text("Session.Offline");
	case SessionState::Starting:
		return obs_module_text("Session.Starting");
	case SessionState::Connecting:
		return obs_module_text("Session.Connecting");
	case SessionState::Live:
		return obs_module_text("Session.Live");
	case SessionState::Reconnecting:
		return obs_module_text("Session.Reconnecting");
	case SessionState::Stopping:
		return obs_module_text("Session.Stopping");
	case SessionState::Error:
		return obs_module_text("Session.Error");
	}
	return "";
}

const char *OutputStateId(OutputState s)
{
	switch (s) {
	case OutputState::Unknown:
		return "Unknown";
	case OutputState::Offline:
		return "Offline";
	case OutputState::Starting:
		return "Starting";
	case OutputState::Connecting:
		return "Connecting";
	case OutputState::Live:
		return "Live";
	case OutputState::Reconnecting:
		return "Reconnecting";
	case OutputState::Stopping:
		return "Stopping";
	case OutputState::Error:
		return "Error";
	case OutputState::Missing:
		return "Missing";
	}
	return "?";
}

const char *OutputStateText(OutputState s)
{
	switch (s) {
	case OutputState::Unknown:
		return obs_module_text("Output.Unknown");
	case OutputState::Offline:
		return obs_module_text("Output.Offline");
	case OutputState::Starting:
		return obs_module_text("Output.Starting");
	case OutputState::Connecting:
		return obs_module_text("Output.Connecting");
	case OutputState::Live:
		return obs_module_text("Output.Live");
	case OutputState::Reconnecting:
		return obs_module_text("Output.Reconnecting");
	case OutputState::Stopping:
		return obs_module_text("Output.Stopping");
	case OutputState::Error:
		return obs_module_text("Output.Error");
	case OutputState::Missing:
		return obs_module_text("Output.Missing");
	}
	return "";
}

const char *OutputStopCodeText(long long code)
{
	/* libobs obs-defs.h OBS_OUTPUT_* codes. Never includes server or key. */
	switch (code) {
	case OBS_OUTPUT_SUCCESS:
		return "stopped";
	case OBS_OUTPUT_BAD_PATH:
		return "invalid server address";
	case OBS_OUTPUT_CONNECT_FAILED:
		return "could not connect to server";
	case OBS_OUTPUT_INVALID_STREAM:
		return "server rejected the stream (check the stream key)";
	case OBS_OUTPUT_ERROR:
		return "output error";
	case OBS_OUTPUT_DISCONNECTED:
		return "disconnected";
	case OBS_OUTPUT_UNSUPPORTED:
		return "unsupported settings";
	case OBS_OUTPUT_NO_SPACE:
		return "no space";
	case OBS_OUTPUT_ENCODE_ERROR:
		return "encoder error";
	default:
		return "stopped with an error";
	}
}

} // namespace msync
