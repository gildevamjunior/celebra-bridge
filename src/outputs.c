/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later
 * Saidas independentes. Cada destino tem sua propria conexao e seu proprio estado. */
#include "outputs.h"
#include "bridge.h"
#include <util/platform.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <string.h>
#include <stdio.h>
/* O intervalo do libobs cresce ate 15 min. Seis tentativas levam cerca de 20 s; depois recomecamos o ciclo,
 * para o destino voltar logo apos uma queda longa da internet. */
#define RETRY_COUNT 6
#define RETRY_CYCLE_NS (5ULL * 1000000000ULL)
#define STOP_TIMEOUT_NS (10ULL * 1000000000ULL)
struct cb_encoder {
	obs_encoder_t *video, *audio;
};
struct cb_output {
	char id[64], format[64], encoder_wanted[64], encoder_used[64];
	int bitrate, fps_divisor;
	obs_data_t *service_cfg; /* contem a chave: nunca registrar */
	video_t *video;
	struct cb_encoder enc;
	obs_service_t *service;
	obs_output_t *output;
	/* Escritos pelos sinais do OBS em outras threads. */
	volatile long state, ended, stop_code, was_live, reconnects;
	bool wanted;
	uint64_t live_since, ended_at, stop_asked;
	uint64_t last_bytes, last_sample;
	double kbps;
	int dropped_before, frames_before;
	char error[256];
};
struct cb_outputs {
	struct cb_output *item[CB_MAX_OUTPUTS];
};
static long get(volatile long *v) { return os_atomic_load_long(v); }
static void set(volatile long *v, long x) { os_atomic_set_long(v, x); }
static void on_start(void *d, calldata_t *c)
{
	UNUSED_PARAMETER(c);
	struct cb_output *o = d;
	set(&o->was_live, 1);
	set(&o->state, CB_LIVE);
}
static void on_reconnect(void *d, calldata_t *c)
{
	UNUSED_PARAMETER(c);
	struct cb_output *o = d;
	if (get(&o->state) == CB_LIVE)
		os_atomic_inc_long(&o->reconnects);
	set(&o->state, CB_RECONNECTING);
}
static void on_stop(void *d, calldata_t *c)
{
	struct cb_output *o = d;
	set(&o->stop_code, (long)calldata_int(c, "code"));
	set(&o->ended, 1);
}
static bool encoder_exists(const char *id)
{
	const char *t;
	for (size_t i = 0; obs_enum_encoder_types(i, &t); i++)
		if (strcmp(t, id) == 0)
			return true;
	return false;
}
static const char *const AUTO_ORDER[] = {"obs_nvenc_h264_tex", "h264_texture_amf", "obs_qsv11_v2", "obs_x264"};
#define AUTO_COUNT (sizeof(AUTO_ORDER) / sizeof(AUTO_ORDER[0]))
obs_data_array_t *cb_encoders_list(void)
{
	obs_data_array_t *a = obs_data_array_create();
	for (size_t i = 0; i < AUTO_COUNT; i++) {
		if (!encoder_exists(AUTO_ORDER[i]))
			continue;
		obs_data_t *d = obs_data_create();
		obs_data_set_string(d, "id", AUTO_ORDER[i]);
		obs_data_set_string(d, "name", obs_encoder_get_display_name(AUTO_ORDER[i]));
		obs_data_set_bool(d, "hardware", strcmp(AUTO_ORDER[i], "obs_x264") != 0);
		obs_data_array_push_back(a, d);
		obs_data_release(d);
	}
	return a;
}
cb_outputs_t *cb_outputs_create(void) { return bzalloc(sizeof(struct cb_outputs)); }
static struct cb_output *find(cb_outputs_t *l, const char *id)
{
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++)
		if (l->item[i] && strcmp(l->item[i]->id, id) == 0)
			return l->item[i];
	return NULL;
}
static void drop_objects(struct cb_output *o)
{
	if (o->output) {
		o->frames_before += obs_output_get_total_frames(o->output);
		o->dropped_before += obs_output_get_frames_dropped(o->output);
	}
	/* A saida primeiro: ela usa o servico e os encoders. */
	obs_output_release(o->output);
	obs_service_release(o->service);
	obs_encoder_release(o->enc.video);
	obs_encoder_release(o->enc.audio);
	o->output = NULL;
	o->service = NULL;
	o->enc.video = o->enc.audio = NULL;
	o->kbps = 0;
	o->last_bytes = 0;
}
static void forget_key(struct cb_output *o)
{
	obs_data_release(o->service_cfg);
	o->service_cfg = NULL;
}
/* Destinos iguais dividem o encoder: a placa codifica uma vez e envia para os dois. */
static struct cb_output *encoder_twin(cb_outputs_t *l, struct cb_output *me, const char *enc)
{
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++) {
		struct cb_output *o = l->item[i];
		if (o && o != me && o->enc.video && o->video == me->video && o->bitrate == me->bitrate &&
		    o->fps_divisor == me->fps_divisor && strcmp(o->encoder_used, enc) == 0)
			return o;
	}
	return NULL;
}
static bool make_encoders(cb_outputs_t *l, struct cb_output *o, const char *enc)
{
	struct cb_output *twin = encoder_twin(l, o, enc);
	if (twin) {
		o->enc.video = obs_encoder_get_ref(twin->enc.video);
		o->enc.audio = obs_encoder_get_ref(twin->enc.audio);
		return o->enc.video && o->enc.audio;
	}
	struct dstr n = {0};
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "rate_control", "CBR");
	obs_data_set_int(s, "bitrate", o->bitrate);
	obs_data_set_int(s, "keyint_sec", 2);
	if (strcmp(enc, "obs_x264") == 0)
		obs_data_set_string(s, "preset", "veryfast");
	dstr_printf(&n, "celebra_video_%s", o->id);
	o->enc.video = obs_video_encoder_create(enc, n.array, s, NULL);
	obs_data_release(s);
	s = obs_data_create();
	obs_data_set_int(s, "bitrate", 160);
	dstr_printf(&n, "celebra_audio_%s", o->id);
	o->enc.audio = obs_audio_encoder_create("ffmpeg_aac", n.array, s, 0, NULL);
	obs_data_release(s);
	dstr_free(&n);
	if (!o->enc.video || !o->enc.audio)
		return false;
	obs_encoder_set_video(o->enc.video, o->video);
	if (o->fps_divisor > 1)
		obs_encoder_set_frame_rate_divisor(o->enc.video, (uint32_t)o->fps_divisor);
	obs_encoder_set_audio(o->enc.audio, obs_get_audio());
	return true;
}
static bool launch_with(cb_outputs_t *l, struct cb_output *o, const char *enc)
{
	snprintf(o->encoder_used, sizeof(o->encoder_used), "%s", enc);
	struct dstr n = {0};
	bool ok = make_encoders(l, o, enc);
	if (ok) {
		dstr_printf(&n, "celebra_servico_%s", o->id);
		o->service = obs_service_create_private("rtmp_custom", n.array, o->service_cfg);
		dstr_printf(&n, "celebra_saida_%s", o->id);
		o->output = obs_output_create("rtmp_output", n.array, NULL, NULL);
		ok = o->service && o->output;
	}
	dstr_free(&n);
	if (ok) {
		obs_output_set_service(o->output, o->service);
		obs_output_set_video_encoder(o->output, o->enc.video);
		obs_output_set_audio_encoder(o->output, o->enc.audio, 0);
		obs_output_set_reconnect_settings(o->output, RETRY_COUNT, 1);
		signal_handler_t *sh = obs_output_get_signal_handler(o->output);
		signal_handler_connect(sh, "start", on_start, o);
		signal_handler_connect(sh, "stop", on_stop, o);
		signal_handler_connect(sh, "reconnect", on_reconnect, o);
		signal_handler_connect(sh, "reconnect_success", on_start, o);
		set(&o->ended, 0);
		o->last_sample = os_gettime_ns();
		ok = obs_output_start(o->output);
	}
	if (!ok) {
		const char *e = o->output ? obs_output_get_last_error(o->output) : NULL;
		snprintf(o->error, sizeof(o->error), "%s", e ? e : "");
		drop_objects(o);
	}
	return ok;
}
static bool launch(cb_outputs_t *l, struct cb_output *o)
{
	if (strcmp(o->encoder_wanted, "auto") != 0)
		return encoder_exists(o->encoder_wanted) && launch_with(l, o, o->encoder_wanted);
	for (size_t i = 0; i < AUTO_COUNT; i++) {
		if (!encoder_exists(AUTO_ORDER[i]))
			continue;
		if (launch_with(l, o, AUTO_ORDER[i]))
			return true;
		CB_LOG(LOG_WARNING, "saida %s: o encoder %s nao abriu", o->id, AUTO_ORDER[i]);
	}
	return false;
}
static bool running(struct cb_output *o)
{
	long s = get(&o->state);
	return s != CB_STOPPED && s != CB_FAILED;
}
const char *cb_outputs_start(cb_outputs_t *l, obs_data_t *cfg, const char *format, video_t *video)
{
	const char *id = obs_data_get_string(cfg, "id"), *server = obs_data_get_string(cfg, "server");
	const char *enc = obs_data_get_string(cfg, "encoder");
	int bitrate = (int)obs_data_get_int(cfg, "bitrate"), div = (int)obs_data_get_int(cfg, "fps_divisor");
	if (!*id || strlen(id) >= sizeof(((struct cb_output *)0)->id) || bitrate < 200 || bitrate > 60000 || div < 0 ||
	    div > 10 || (strncmp(server, "rtmp://", 7) != 0 && strncmp(server, "rtmps://", 8) != 0))
		return "invalid";
	struct cb_output *o = find(l, id);
	if (o && (running(o) || o->output))
		return "already_active";
	size_t slot = 0;
	if (!o) {
		while (slot < CB_MAX_OUTPUTS && l->item[slot] && running(l->item[slot]))
			slot++;
		if (slot == CB_MAX_OUTPUTS)
			return "too_many";
		if (l->item[slot]) {
			drop_objects(l->item[slot]);
			forget_key(l->item[slot]);
		} else {
			l->item[slot] = bzalloc(sizeof(struct cb_output));
		}
		o = l->item[slot];
	}
	forget_key(o);
	memset(o, 0, sizeof(*o));
	snprintf(o->id, sizeof(o->id), "%s", id);
	snprintf(o->format, sizeof(o->format), "%s", format);
	snprintf(o->encoder_wanted, sizeof(o->encoder_wanted), "%s", *enc ? enc : "auto");
	o->bitrate = bitrate;
	o->fps_divisor = div > 1 ? div : 1;
	o->video = video;
	o->service_cfg = obs_data_create();
	obs_data_set_string(o->service_cfg, "server", server);
	obs_data_set_string(o->service_cfg, "key", obs_data_get_string(cfg, "key"));
	o->wanted = true;
	set(&o->state, CB_CONNECTING);
	if (!launch(l, o)) {
		o->wanted = false;
		set(&o->state, CB_FAILED);
		set(&o->stop_code, OBS_OUTPUT_ENCODE_ERROR);
		forget_key(o);
		return "start_failed";
	}
	CB_LOG(LOG_INFO, "saida %s: conectando, formato %s, encoder %s, %d kbps", o->id, o->format, o->encoder_used,
	       o->bitrate);
	return NULL;
}
const char *cb_outputs_stop(cb_outputs_t *l, const char *id)
{
	struct cb_output *o = find(l, id);
	if (!o)
		return "not_found";
	if (!running(o))
		return NULL;
	o->wanted = false;
	o->stop_asked = os_gettime_ns();
	set(&o->state, CB_STOPPING);
	if (o->output)
		obs_output_stop(o->output);
	else
		set(&o->ended, 1); /* entre dois ciclos de reconexao */
	return NULL;
}
bool cb_outputs_format_busy(cb_outputs_t *l, const char *format)
{
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++)
		if (l->item[i] && (running(l->item[i]) || l->item[i]->output) &&
		    (!format || strcmp(l->item[i]->format, format) == 0))
			return true;
	return false;
}
bool cb_outputs_any_active(cb_outputs_t *l) { return cb_outputs_format_busy(l, NULL); }
static void finish(cb_outputs_t *l, struct cb_output *o)
{
	const long code = get(&o->stop_code);
	const char *e = o->output ? obs_output_get_last_error(o->output) : NULL;
	if (e)
		snprintf(o->error, sizeof(o->error), "%s", e);
	drop_objects(o);
	const bool network = code == OBS_OUTPUT_DISCONNECTED || code == OBS_OUTPUT_CONNECT_FAILED;
	if (o->wanted && get(&o->was_live) && network) {
		set(&o->state, CB_RECONNECTING);
		o->ended_at = os_gettime_ns();
		return;
	}
	const bool clean = !o->wanted || code == OBS_OUTPUT_SUCCESS;
	o->wanted = false;
	set(&o->state, clean ? CB_STOPPED : CB_FAILED);
	forget_key(o);
	CB_LOG(clean ? LOG_INFO : LOG_WARNING, "saida %s: encerrada, codigo %ld", o->id, code);
	UNUSED_PARAMETER(l);
}
void cb_outputs_tick(cb_outputs_t *l)
{
	const uint64_t now = os_gettime_ns();
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++) {
		struct cb_output *o = l->item[i];
		if (!o || !running(o))
			continue;
		const long state = get(&o->state);
		if (state == CB_LIVE && !o->live_since)
			o->live_since = now;
		else if (state != CB_LIVE)
			o->live_since = 0;
		if (o->output) {
			uint64_t bytes = obs_output_get_total_bytes(o->output);
			if (now > o->last_sample) {
				double s = (double)(now - o->last_sample) / 1e9;
				double k = bytes >= o->last_bytes ? (double)(bytes - o->last_bytes) * 0.008 / s : 0;
				o->kbps = state == CB_LIVE ? (o->kbps > 0 ? o->kbps * 0.7 + k * 0.3 : k) : 0;
			}
			o->last_bytes = bytes;
			o->last_sample = now;
		}
		/* O sinal chega antes de o OBS terminar com a saida. */
		if (get(&o->ended) && (!o->output || !obs_output_active(o->output))) {
			set(&o->ended, 0);
			if (o->output || !o->wanted)
				finish(l, o);
		} else if (state == CB_STOPPING && o->output && now - o->stop_asked > STOP_TIMEOUT_NS) {
			CB_LOG(LOG_WARNING, "saida %s: encerramento forcado", o->id);
			obs_output_force_stop(o->output);
			o->stop_asked = now;
		} else if (state == CB_RECONNECTING && !o->output && now - o->ended_at > RETRY_CYCLE_NS) {
			o->ended_at = now;
			if (launch(l, o))
				CB_LOG(LOG_INFO, "saida %s: novo ciclo de reconexao", o->id);
		}
	}
}
static const char *state_name(long s)
{
	static const char *const n[] = {"stopped", "connecting", "live", "reconnecting", "stopping", "failed"};
	return n[s];
}
static const char *error_name(long c)
{
	switch (c) {
	case OBS_OUTPUT_SUCCESS: return "";
	case OBS_OUTPUT_BAD_PATH: return "bad_address";
	case OBS_OUTPUT_CONNECT_FAILED: return "connect_failed";
	case OBS_OUTPUT_INVALID_STREAM: return "rejected";
	case OBS_OUTPUT_DISCONNECTED: return "disconnected";
	case OBS_OUTPUT_ENCODE_ERROR: return "encoder";
	case OBS_OUTPUT_UNSUPPORTED: return "unsupported";
	default: return "error";
	}
}
obs_data_array_t *cb_outputs_status(cb_outputs_t *l)
{
	obs_data_array_t *a = obs_data_array_create();
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++) {
		struct cb_output *o = l->item[i];
		if (!o)
			continue;
		const long state = get(&o->state);
		obs_data_t *d = obs_data_create();
		obs_data_set_string(d, "id", o->id);
		obs_data_set_string(d, "format", o->format);
		obs_data_set_string(d, "state", state_name(state));
		obs_data_set_string(d, "error", state == CB_FAILED || state == CB_RECONNECTING ? error_name(get(&o->stop_code)) : "");
		obs_data_set_string(d, "error_detail", o->error);
		obs_data_set_string(d, "encoder", o->encoder_used);
		obs_data_set_double(d, "kbps", o->kbps);
		obs_data_set_int(d, "live_seconds", o->live_since ? (long long)((os_gettime_ns() - o->live_since) / 1000000000ULL) : 0);
		obs_data_set_int(d, "reconnects", get(&o->reconnects));
		obs_data_set_int(d, "frames", o->frames_before + (o->output ? obs_output_get_total_frames(o->output) : 0));
		obs_data_set_int(d, "dropped", o->dropped_before + (o->output ? obs_output_get_frames_dropped(o->output) : 0));
		obs_data_set_double(d, "congestion", o->output ? obs_output_get_congestion(o->output) : 0);
		obs_data_array_push_back(a, d);
		obs_data_release(d);
	}
	return a;
}
void cb_outputs_destroy(cb_outputs_t *l)
{
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++)
		if (l->item[i])
			cb_outputs_stop(l, l->item[i]->id);
	for (int k = 0; k < 60 && cb_outputs_any_active(l); k++) {
		os_sleep_ms(50);
		cb_outputs_tick(l);
	}
	for (size_t i = 0; i < CB_MAX_OUTPUTS; i++) {
		struct cb_output *o = l->item[i];
		if (!o)
			continue;
		if (o->output && obs_output_active(o->output))
			obs_output_force_stop(o->output);
		drop_objects(o);
		forget_key(o);
		bfree(o);
	}
	bfree(l);
}
