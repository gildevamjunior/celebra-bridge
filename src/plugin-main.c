/* Celebra Bridge, plugin para OBS Studio. SPDX-License-Identifier: GPL-2.0-or-later */
#include <obs-module.h>
#include <obs-frontend-api.h>
#include "bridge.h"
#include "server.h"
OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("CELEBRA")
MODULE_EXPORT const char *obs_module_name(void) { return "Celebra Bridge"; }
MODULE_EXPORT const char *obs_module_description(void)
{
	return "Formatos e destinos de transmissao controlados pelo CELEBRA";
}
static cb_bridge_t *bridge;
static cb_server_t *server;
static char *handle(void *p, const char *request) { return cb_bridge_handle(p, request); }
static void close_all(void)
{
	/* O canal primeiro: depois disso nenhum comando novo chega. */
	cb_server_stop(server);
	cb_bridge_destroy(bridge);
	server = NULL;
	bridge = NULL;
}
static void on_event(enum obs_frontend_event ev, void *p)
{
	UNUSED_PARAMETER(p);
	switch (ev) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		if (!bridge) {
			bridge = cb_bridge_create();
			server = cb_server_start(handle, bridge);
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		if (bridge)
			cb_bridge_release_sources(bridge);
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		if (bridge)
			cb_bridge_reload_sources(bridge);
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		close_all();
		break;
	default:
		break;
	}
}
bool obs_module_load(void)
{
	/* Os canvas independentes existem com esta API desde a versao 33. */
	if (obs_get_version() < MAKE_SEMANTIC_VERSION(33, 0, 0)) {
		CB_LOG(LOG_ERROR, "requer o OBS 33.0 ou mais novo; este e o %s", obs_get_version_string());
		return false;
	}
	obs_frontend_add_event_callback(on_event, NULL);
	CB_LOG(LOG_INFO, "versao %s carregada", CB_VERSION);
	return true;
}
void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(on_event, NULL);
	close_all();
}
