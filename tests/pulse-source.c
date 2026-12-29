/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "pulse-source.h"
#include <util/platform.h>
#include <util/threading.h>
#include <graphics/vec4.h>
#include <math.h>
#define PERIOD_NS 2000000000ULL
#define ON_NS 100000000ULL
#define RATE 48000
#define FRAMES 480
struct pulse {
	obs_source_t *source;
	uint32_t w, h, color;
	bool audio;
	volatile long stop;
	pthread_t thread;
};
static const char *pulse_name(void *u)
{
	UNUSED_PARAMETER(u);
	return "Celebra pulso de teste";
}
static void *audio_thread(void *data)
{
	struct pulse *p = data;
	float buf[FRAMES];
	uint64_t ts = os_gettime_ns();
	ts -= ts % 10000000ULL;
	while (!os_atomic_load_long(&p->stop)) {
		for (int i = 0; i < FRAMES; i++) {
			uint64_t t = (ts + (uint64_t)i * 1000000000ULL / RATE) % PERIOD_NS;
			buf[i] = t < ON_NS ? 0.5f * sinf((float)(2.0 * 3.14159265358979 * 1000.0 * (double)t / 1e9)) : 0.0f;
		}
		struct obs_source_audio a = {0};
		a.data[0] = (const uint8_t *)buf;
		a.frames = FRAMES;
		a.speakers = SPEAKERS_MONO;
		a.format = AUDIO_FORMAT_FLOAT;
		a.samples_per_sec = RATE;
		a.timestamp = ts;
		obs_source_output_audio(p->source, &a);
		ts += 10000000ULL;
		os_sleepto_ns(ts);
	}
	return NULL;
}
static void *pulse_create(obs_data_t *s, obs_source_t *source)
{
	struct pulse *p = bzalloc(sizeof(*p));
	p->source = source;
	p->w = (uint32_t)obs_data_get_int(s, "w");
	p->h = (uint32_t)obs_data_get_int(s, "h");
	p->color = (uint32_t)obs_data_get_int(s, "color");
	p->audio = obs_data_get_bool(s, "audio");
	if (p->audio && pthread_create(&p->thread, NULL, audio_thread, p) != 0)
		p->audio = false;
	return p;
}
static void pulse_destroy(void *data)
{
	struct pulse *p = data;
	os_atomic_set_long(&p->stop, 1);
	if (p->audio)
		pthread_join(p->thread, NULL);
	bfree(p);
}
static uint32_t pulse_w(void *d) { return ((struct pulse *)d)->w; }
static uint32_t pulse_h(void *d) { return ((struct pulse *)d)->h; }
static void fill(uint32_t color, uint32_t w, uint32_t h)
{
	struct vec4 c;
	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	vec4_from_rgba(&c, color);
	gs_effect_set_vec4(gs_effect_get_param_by_name(solid, "color"), &c);
	while (gs_effect_loop(solid, "Solid"))
		gs_draw_sprite(0, 0, w, h);
}
static void pulse_render(void *data, gs_effect_t *e)
{
	UNUSED_PARAMETER(e);
	struct pulse *p = data;
	uint64_t t = obs_get_video_frame_time() % PERIOD_NS;
	fill(t < ON_NS ? 0xFFFFFFFF : p->color, p->w, p->h);
	/* barra em movimento: torna travamentos visiveis no video gravado */
	gs_matrix_push();
	gs_matrix_translate3f((float)((double)t / PERIOD_NS * (p->w - 40)), (float)(p->h * 3 / 4), 0.0f);
	fill(0xFF00D7FF, 40, p->h / 8);
	gs_matrix_pop();
}
void cb_pulse_register(void)
{
	static struct obs_source_info info = {
		.id = "celebra_poc_pulse",
		.type = OBS_SOURCE_TYPE_INPUT,
		.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_AUDIO | OBS_SOURCE_CAP_DISABLED,
		.get_name = pulse_name,
		.create = pulse_create,
		.destroy = pulse_destroy,
		.get_width = pulse_w,
		.get_height = pulse_h,
		.video_render = pulse_render,
	};
	obs_register_source(&info);
}
obs_source_t *cb_pulse_create(const char *name, uint32_t w, uint32_t h, uint32_t color, bool audio)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_int(s, "w", w);
	obs_data_set_int(s, "h", h);
	obs_data_set_int(s, "color", color);
	obs_data_set_bool(s, "audio", audio);
	obs_source_t *src = obs_source_create("celebra_poc_pulse", name, s, NULL);
	obs_data_release(s);
	return src;
}
