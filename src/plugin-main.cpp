/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "sync-controller.hpp"
#include "sync-dock.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")
OBS_MODULE_AUTHOR("Multistream Sync contributors")

static constexpr const char *kDockId = "MultistreamSyncDock";

static msync::SyncController *g_controller = nullptr;

const char *obs_module_name(void)
{
	return "Multistream Sync";
}

const char *obs_module_description(void)
{
	return obs_module_text("Description");
}

bool obs_module_load(void)
{
	/* The controller is independent of the dock: synchronization keeps working
	 * when the dock is hidden, closed or could not be created. */
	g_controller = new msync::SyncController();

	auto *dock = new msync::SyncDock(g_controller);
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("DockTitle"), dock)) {
		delete dock;
		obs_log(LOG_WARNING, "%s", "could not add the dock; synchronization still works without it");
	}
	return true;
}

void obs_module_unload(void)
{
	/* The dock is owned and destroyed by OBS's main window. */
	delete g_controller;
	g_controller = nullptr;
}
