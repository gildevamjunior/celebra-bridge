/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later */
#include "bridge.h"
#include "formats.h"
#include "outputs.h"
#include <util/platform.h>
#include <util/threading.h>
#include <string.h>
struct cb_bridge {
	pthread_mutex_t lock;
	cb_formats_t *formats;
	cb_outputs_t *outputs;
	os_event_t *stop;
	pthread_t ticker;
	bool ticking;
	os_cpu_usage_info_t *cpu;
};
static void *ticker(void *p)
{
	struct cb_bridge *b = p;
	os_set_thread_name("celebra-bridge: saidas");
	while (os_event_timedwait(b->stop, 500) == ETIMEDOUT) {
		pthread_mutex_lock(&b->lock);
		cb_outputs_tick(b->outputs);
		pthread_mutex_unlock(&b->lock);
	}
	return NULL;
}
cb_bridge_t *cb_bridge_create(void)
{
	struct cb_bridge *b = bzalloc(sizeof(*b));
	pthread_mutex_init(&b->lock, NULL);
	os_event_init(&b->stop, OS_EVENT_TYPE_MANUAL);
	b->formats = cb_formats_create();
	b->outputs = cb_outputs_create();
	b->cpu = os_cpu_usage_info_start();
	b->ticking = pthread_create(&b->ticker, NULL, ticker, b) == 0;
	return b;
}
void cb_bridge_destroy(cb_bridge_t *b)
{
	if (!b)
		return;
	os_event_signal(b->stop);
	if (b->ticking)
		pthread_join(b->ticker, NULL);
	cb_outputs_destroy(b->outputs);
	cb_formats_destroy(b->formats);
	os_cpu_usage_info_destroy(b->cpu);
	os_event_destroy(b->stop);
	pthread_mutex_destroy(&b->lock);
	bfree(b);
}
void cb_bridge_release_sources(cb_bridge_t *b)
{
	pthread_mutex_lock(&b->lock);
	cb_formats_release_sources(b->formats);
	pthread_mutex_unlock(&b->lock);
}
void cb_bridge_reload_sources(cb_bridge_t *b)
{
	pthread_mutex_lock(&b->lock);
	cb_formats_reload_sources(b->formats);
	pthread_mutex_unlock(&b->lock);
}
static void put_array(obs_data_t *d, const char *name, obs_data_array_t *a)
{
	obs_data_set_array(d, name, a);
	obs_data_array_release(a);
}
static void hello(obs_data_t *r)
{
	struct obs_video_info v;
	obs_data_set_int(r, "protocol", CB_PROTOCOL);
	obs_data_set_string(r, "plugin_version", CB_VERSION);
	obs_data_set_string(r, "obs_version", obs_get_version_string());
	if (obs_get_video_info(&v)) {
		obs_data_set_double(r, "fps", (double)v.fps_num / v.fps_den);
		obs_data_set_int(r, "width", v.output_width);
		obs_data_set_int(r, "height", v.output_height);
	}
	put_array(r, "encoders", cb_encoders_list());
}
static void status(cb_bridge_t *b, obs_data_t *r)
{
	put_array(r, "outputs", cb_outputs_status(b->outputs));
	put_array(r, "formats", cb_formats_status(b->formats));
	obs_data_set_double(r, "fps", obs_get_active_fps());
	obs_data_set_double(r, "render_ms", (double)obs_get_average_frame_time_ns() / 1e6);
	obs_data_set_int(r, "frames", obs_get_total_frames());
	obs_data_set_int(r, "lagged", obs_get_lagged_frames());
	obs_data_set_double(r, "cpu_percent", os_cpu_usage_info_query(b->cpu));
	obs_data_set_double(r, "memory_mb", (double)os_get_proc_resident_size() / 1048576.0);
}
static const char *run(cb_bridge_t *b, const char *cmd, obs_data_t *q, obs_data_t *r)
{
	const char *id = obs_data_get_string(q, "target");
	const char *err = "invalid";
	if (strcmp(cmd, "hello") == 0) {
		hello(r);
		return NULL;
	}
	if (strcmp(cmd, "status") == 0) {
		status(b, r);
		return NULL;
	}
	if (strcmp(cmd, "sources") == 0) {
		put_array(r, "sources", cb_sources_list());
		return NULL;
	}
	if (strcmp(cmd, "preview") == 0) {
		obs_data_t *p = cb_formats_preview(b->formats, id, (uint32_t)obs_data_get_int(q, "width"));
		if (!p)
			return "not_found";
		obs_data_apply(r, p);
		obs_data_release(p);
		return NULL;
	}
	if (strcmp(cmd, "output.stop") == 0)
		return cb_outputs_stop(b->outputs, id);
	if (strcmp(cmd, "format.remove") == 0)
		return cb_outputs_format_busy(b->outputs, id) ? "busy" : cb_formats_remove(b->formats, id);
	obs_data_t *cfg = obs_data_get_obj(q, "config");
	if (cfg && strcmp(cmd, "output.start") == 0) {
		const char *f = obs_data_get_string(cfg, "format");
		video_t *v = cb_formats_video(b->formats, f, cb_outputs_format_busy(b->outputs, f));
		err = v ? cb_outputs_start(b->outputs, cfg, f, v) : "format_missing";
	} else if (cfg && strcmp(cmd, "format.apply") == 0) {
		err = cb_formats_apply(b->formats, cfg, cb_outputs_format_busy(b->outputs, obs_data_get_string(cfg, "id")));
	} else if (!cfg) {
		err = "invalid";
	} else {
		err = "unknown_command";
	}
	obs_data_release(cfg);
	return err;
}
char *cb_bridge_handle(cb_bridge_t *b, const char *request)
{
	obs_data_t *q = obs_data_create_from_json(request);
	obs_data_t *r = obs_data_create(), *data = obs_data_create();
	const char *err = "invalid";
	if (q) {
		pthread_mutex_lock(&b->lock);
		err = run(b, obs_data_get_string(q, "cmd"), q, data);
		pthread_mutex_unlock(&b->lock);
		obs_data_set_int(r, "id", obs_data_get_int(q, "id"));
	}
	obs_data_set_bool(r, "ok", err == NULL);
	if (err)
		obs_data_set_string(r, "error", err);
	else
		obs_data_set_obj(r, "data", data);
	char *out = bstrdup(obs_data_get_json(r));
	obs_data_release(data);
	obs_data_release(r);
	obs_data_release(q);
	return out;
}
