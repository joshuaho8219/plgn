/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "sync-settings.hpp"

#include <obs-module.h>
#include <util/platform.h>
#include <plugin-support.h>

#include <algorithm>

namespace msync {

static constexpr const char *kFileName = "settings.json";
static constexpr int kSchemaVersion = 1;
/* Defensive limits for a file the user could edit by hand. */
static constexpr size_t kMaxProfiles = 256;
static constexpr size_t kMaxOutputsPerProfile = 64;
static constexpr size_t kMaxNameLength = 256;

static bool ValidName(const char *s)
{
	if (!s || !*s)
		return false;
	return strlen(s) <= kMaxNameLength;
}

void SyncSettings::Load()
{
	prefs_ = Preferences();
	selection_.clear();

	char *path = obs_module_config_path(kFileName);
	if (!path)
		return;
	obs_data_t *root = os_file_exists(path) ? obs_data_create_from_json_file_safe(path, "bak") : nullptr;
	bfree(path);
	if (!root)
		return; // first run: defaults

	obs_data_t *defaults = obs_data_create();
	obs_data_set_bool(defaults, "sync_enabled", prefs_.syncEnabled);
	obs_data_set_bool(defaults, "auto_start", prefs_.autoStart);
	obs_data_set_bool(defaults, "auto_stop", prefs_.autoStop);
	obs_data_set_bool(defaults, "stop_manually_started", prefs_.stopManuallyStarted);
	obs_data_set_int(defaults, "start_delay_seconds", prefs_.startDelaySeconds);
	obs_data_set_bool(defaults, "verbose_logging", prefs_.verboseLogging);
	obs_data_apply(defaults, root);

	prefs_.syncEnabled = obs_data_get_bool(defaults, "sync_enabled");
	prefs_.autoStart = obs_data_get_bool(defaults, "auto_start");
	prefs_.autoStop = obs_data_get_bool(defaults, "auto_stop");
	prefs_.stopManuallyStarted = obs_data_get_bool(defaults, "stop_manually_started");
	prefs_.startDelaySeconds =
		(int)std::clamp<long long>(obs_data_get_int(defaults, "start_delay_seconds"), 0, kMaxStartDelaySeconds);
	prefs_.verboseLogging = obs_data_get_bool(defaults, "verbose_logging");
	obs_data_release(defaults);

	obs_data_array_t *profiles = obs_data_get_array(root, "profiles");
	const size_t pc = std::min(obs_data_array_count(profiles), kMaxProfiles);
	for (size_t i = 0; i < pc; i++) {
		obs_data_t *p = obs_data_array_item(profiles, i);
		if (!p)
			continue;
		const char *profile = obs_data_get_string(p, "profile");
		obs_data_array_t *outs = obs_data_get_array(p, "selected_outputs");
		if (ValidName(profile)) {
			auto &set = selection_[profile];
			const size_t oc = std::min(obs_data_array_count(outs), kMaxOutputsPerProfile);
			for (size_t j = 0; j < oc; j++) {
				obs_data_t *o = obs_data_array_item(outs, j);
				const char *name = o ? obs_data_get_string(o, "name") : nullptr;
				if (ValidName(name))
					set.insert(name);
				obs_data_release(o);
			}
		}
		obs_data_array_release(outs);
		obs_data_release(p);
	}
	obs_data_array_release(profiles);
	obs_data_release(root);
}

bool SyncSettings::Save() const
{
	char *path = obs_module_config_path(kFileName);
	if (!path)
		return false;

	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}

	obs_data_t *root = obs_data_create();
	obs_data_set_int(root, "schema_version", kSchemaVersion);
	obs_data_set_bool(root, "sync_enabled", prefs_.syncEnabled);
	obs_data_set_bool(root, "auto_start", prefs_.autoStart);
	obs_data_set_bool(root, "auto_stop", prefs_.autoStop);
	obs_data_set_bool(root, "stop_manually_started", prefs_.stopManuallyStarted);
	obs_data_set_int(root, "start_delay_seconds", prefs_.startDelaySeconds);
	obs_data_set_bool(root, "verbose_logging", prefs_.verboseLogging);

	obs_data_array_t *profiles = obs_data_array_create();
	for (const auto &[profile, outputs] : selection_) {
		if (outputs.empty())
			continue;
		obs_data_t *p = obs_data_create();
		obs_data_set_string(p, "profile", profile.c_str());
		obs_data_array_t *outs = obs_data_array_create();
		for (const auto &name : outputs) {
			obs_data_t *o = obs_data_create();
			obs_data_set_string(o, "name", name.c_str());
			obs_data_array_push_back(outs, o);
			obs_data_release(o);
		}
		obs_data_set_array(p, "selected_outputs", outs);
		obs_data_array_release(outs);
		obs_data_array_push_back(profiles, p);
		obs_data_release(p);
	}
	obs_data_set_array(root, "profiles", profiles);
	obs_data_array_release(profiles);

	const bool ok = obs_data_save_json_safe(root, path, "tmp", "bak");
	obs_data_release(root);
	bfree(path);
	if (!ok)
		obs_log(LOG_WARNING, "%s", "could not save settings");
	return ok;
}

bool SyncSettings::IsSelected(const std::string &profile, const std::string &output) const
{
	auto it = selection_.find(profile);
	return it != selection_.end() && it->second.count(output) != 0;
}

std::set<std::string> SyncSettings::SelectedFor(const std::string &profile) const
{
	auto it = selection_.find(profile);
	return it == selection_.end() ? std::set<std::string>() : it->second;
}

void SyncSettings::SetSelected(const std::string &profile, const std::string &output, bool selected)
{
	if (profile.empty() || output.empty() || output.size() > kMaxNameLength)
		return;
	if (selected) {
		auto &set = selection_[profile];
		if (set.size() < kMaxOutputsPerProfile)
			set.insert(output);
	} else {
		auto it = selection_.find(profile);
		if (it != selection_.end())
			it->second.erase(output);
	}
}

void SyncSettings::RenameProfile(const std::string &from, const std::string &to)
{
	if (from.empty() || to.empty() || from == to)
		return;
	auto it = selection_.find(from);
	if (it == selection_.end())
		return;
	auto outputs = std::move(it->second);
	selection_.erase(it);
	selection_[to] = std::move(outputs);
}

} // namespace msync
