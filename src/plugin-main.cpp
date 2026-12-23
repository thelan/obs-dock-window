/*
Dock Window for OBS
Copyright (C) 2026 thelan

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

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>

#include "browser-dock.hpp"
#include "canvas-dock.hpp"
#include "window-manager.hpp"

#include <QAction>
#include <QMainWindow>
#include <QMenu>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Separate windows (e.g. for a second monitor) holding canvas previews, browser panels, audio mixer and stats docks";
}

static DockWindowManager *manager = nullptr;
static QMenu *toolsMenu = nullptr;

static void CreateManager()
{
	if (manager)
		return;

	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	BrowserPanelsInit();
	CanvasUpdatePreviewScene();

	manager = new DockWindowManager(main, toolsMenu);
	manager->Load();
}

static void DestroyManager()
{
	if (manager) {
		manager->Shutdown();
		delete manager;
		manager = nullptr;
	}
	BrowserPanelsShutdown();
	CanvasClearPreviewScene();
}

static void FrontendEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		CreateManager();
		break;
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		CanvasUpdatePreviewScene();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		CanvasClearPreviewScene();
		break;
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		/* emitted before OBS clears scene data: release our sources,
		 * faders and browsers here */
		DestroyManager();
		break;
	default:
		break;
	}
}

bool obs_module_load(void)
{
	/* Tools > Dock Windows submenu, filled by the manager when opened */
	auto *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("Dock Windows"));
	toolsMenu = new QMenu(static_cast<QWidget *>(obs_frontend_get_main_window()));
	action->setMenu(toolsMenu);

	obs_frontend_add_event_callback(FrontendEvent, nullptr);
	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(FrontendEvent, nullptr);
	obs_log(LOG_INFO, "plugin unloaded");
}
