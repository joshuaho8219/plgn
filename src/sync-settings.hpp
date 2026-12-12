/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <map>
#include <set>
#include <string>

namespace msync {

struct Preferences {
	bool syncEnabled = true;          // master switch
	bool autoStart = true;            // start selected outputs with the primary stream
	bool autoStop = true;             // stop selected outputs with the primary stream
	bool stopManuallyStarted = true;  // also stop selected outputs that sync did not start
	int startDelaySeconds = 0;        // extra wait after the primary encoder is active
	bool verboseLogging = false;
};

/*
 * Persists ONLY synchronization preferences and the user-chosen labels of the
 * selected Aitum outputs, per OBS profile, in OBS's per-plugin configuration
 * directory (obs_module_config_path):
 *   Windows: %APPDATA%\obs-studio\plugin_config\multistream-sync\settings.json
 * Nothing else is ever written. No stream keys, URLs or credentials.
 */
class SyncSettings {
public:
	static constexpr int kMaxStartDelaySeconds = 30;

	void Load();
	bool Save() const;

	Preferences &Prefs() { return prefs_; }
	const Preferences &Prefs() const { return prefs_; }

	bool IsSelected(const std::string &profile, const std::string &output) const;
	std::set<std::string> SelectedFor(const std::string &profile) const;
	void SetSelected(const std::string &profile, const std::string &output, bool selected);
	void RenameProfile(const std::string &from, const std::string &to);

private:
	Preferences prefs_;
	std::map<std::string, std::set<std::string>> selection_; // profile -> outputs
};

} // namespace msync
