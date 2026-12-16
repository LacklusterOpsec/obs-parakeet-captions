/*
Plugin Name
Copyright (C) <Year> <Developer> <Email Address>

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

#include <obs-module.h>
#include <plugin-support.h>

#include "parakeet-common.h"
#include "manager-dialog.h"
#include "model-manager.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

bool obs_module_load(void)
{
	obs_register_source(&parakeet_caption_filter_info);
	pc_models_init();

	PC_LOG_INFO("plugin loaded (version %s): %s", PLUGIN_VERSION,
		    parakeet_caption_filter_info.id);
	return true;
}

void obs_module_unload(void)
{
	pc_manager_dialog_shutdown();
	pc_models_shutdown();
	PC_LOG_INFO("plugin unloaded");
}
