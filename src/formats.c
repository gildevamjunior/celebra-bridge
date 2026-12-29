/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later
 * Formatos adicionais. Cada um tem seu canvas e sua cena, com posicoes proprias para as fontes do usuario.
 * As fontes sao compartilhadas com a cena principal, e nada e gravado na colecao de cenas. */
#include "formats.h"
#include "bridge.h"
#include "obs-compat/canvas.h"
#include <util/dstr.h>
#include <graphics/vec2.h>
#include <string.h>
#include <stdio.h>
#define MAX_ITEMS 32
struct cb_format {
	char id[64];
	uint32_t w, h, fps_num, fps_den;
	obs_data_t *cfg;
	cb_canvas_t *canvas;
	obs_scene_t *scene;
	int missing;
};
struct cb_formats {
	struct cb_format item[CB_MAX_FORMATS];
};
cb_formats_t *cb_formats_create(void) { return bzalloc(sizeof(struct cb_formats)); }
static struct cb_format *find(cb_formats_t *l, const char *id)
{
	for (size_t i = 0; i < CB_MAX_FORMATS; i++)
		if (l->item[i].canvas && strcmp(l->item[i].id, id) == 0)
			return &l->item[i];
	return NULL;
}
static bool remove_item(obs_scene_t *s, obs_sceneitem_t *it, void *p)
{
	UNUSED_PARAMETER(s);
	UNUSED_PARAMETER(p);
	obs_sceneitem_remove(it);
	return true;
}
static void place(obs_sceneitem_t *it, obs_data_t *d)
{
	const char *fit = obs_data_get_string(d, "fit"), *focus = obs_data_get_string(d, "focus");
	struct obs_transform_info t = {0};
	vec2_set(&t.pos, (float)obs_data_get_double(d, "x"), (float)obs_data_get_double(d, "y"));
	vec2_set(&t.scale, 1.0f, 1.0f);
	vec2_set(&t.bounds, (float)obs_data_get_double(d, "w"), (float)obs_data_get_double(d, "h"));
	t.alignment = OBS_ALIGN_LEFT | OBS_ALIGN_TOP;
	t.bounds_type = strcmp(fit, "cover") == 0     ? OBS_BOUNDS_SCALE_OUTER
			: strcmp(fit, "stretch") == 0 ? OBS_BOUNDS_STRETCH
						      : OBS_BOUNDS_SCALE_INNER;
	t.bounds_alignment = strcmp(focus, "start") == 0 ? OBS_ALIGN_LEFT | OBS_ALIGN_TOP
			     : strcmp(focus, "end") == 0 ? OBS_ALIGN_RIGHT | OBS_ALIGN_BOTTOM
							 : OBS_ALIGN_CENTER;
	t.crop_to_bounds = true;
	obs_sceneitem_set_info2(it, &t);
	obs_sceneitem_set_visible(it, !obs_data_get_bool(d, "hidden"));
}
/* Roda com a cena travada: a troca aparece inteira em um unico quadro. */
static void rebuild(void *p, obs_scene_t *scene)
{
	struct cb_format *f = p;
	obs_scene_enum_items(scene, remove_item, NULL);
	f->missing = 0;
	obs_data_array_t *items = obs_data_get_array(f->cfg, "items");
	size_t n = obs_data_array_count(items);
	for (size_t i = 0; i < n; i++) {
		obs_data_t *d = obs_data_array_item(items, i);
		obs_source_t *s = obs_get_source_by_uuid(obs_data_get_string(d, "source"));
		obs_sceneitem_t *it = s ? obs_scene_add(scene, s) : NULL;
		if (it)
			place(it, d);
		else
			f->missing++;
		obs_source_release(s);
		obs_data_release(d);
	}
	obs_data_array_release(items);
}
static void close_canvas(struct cb_format *f)
{
	if (f->scene)
		obs_scene_enum_items(f->scene, remove_item, NULL);
	cb_canvas_remove_scene(f->scene);
	obs_scene_release(f->scene);
	cb_canvas_destroy(f->canvas);
	f->scene = NULL;
	f->canvas = NULL;
}
static bool open_canvas(struct cb_format *f)
{
	struct obs_video_info ovi;
	struct dstr n = {0};
	if (!obs_get_video_info(&ovi))
		return false;
	dstr_printf(&n, "Celebra %s", f->id);
	f->canvas = cb_canvas_create(n.array, f->w, f->h, f->w, f->h);
	if (f->canvas)
		f->scene = cb_canvas_add_scene(f->canvas, n.array);
	dstr_free(&n);
	if (!f->scene) {
		close_canvas(f);
		return false;
	}
	f->fps_num = ovi.fps_num;
	f->fps_den = ovi.fps_den;
	cb_canvas_show_scene(f->canvas, f->scene);
	obs_scene_atomic_update(f->scene, rebuild, f);
	return true;
}
static void wipe(struct cb_format *f)
{
	close_canvas(f);
	obs_data_release(f->cfg);
	memset(f, 0, sizeof(*f));
}
const char *cb_formats_apply(cb_formats_t *l, obs_data_t *cfg, bool busy)
{
	const char *id = obs_data_get_string(cfg, "id");
	const long long w = obs_data_get_int(cfg, "width"), h = obs_data_get_int(cfg, "height");
	obs_data_array_t *items = obs_data_get_array(cfg, "items");
	const size_t n = obs_data_array_count(items);
	obs_data_array_release(items);
	if (!*id || strlen(id) >= sizeof(l->item[0].id) || strcmp(id, CB_MAIN_FORMAT) == 0 || w < 128 || h < 128 ||
	    w > 3840 || h > 3840 || w % 4 || h % 2 || n > MAX_ITEMS)
		return "invalid";
	struct cb_format *f = find(l, id);
	const bool resize = f && (f->w != (uint32_t)w || f->h != (uint32_t)h);
	if (resize && busy)
		return "busy";
	if (!f) {
		for (size_t i = 0; i < CB_MAX_FORMATS && !f; i++)
			if (!l->item[i].canvas)
				f = &l->item[i];
		if (!f)
			return "too_many";
		wipe(f);
		snprintf(f->id, sizeof(f->id), "%s", id);
	}
	obs_data_addref(cfg);
	obs_data_release(f->cfg);
	f->cfg = cfg;
	f->w = (uint32_t)w;
	f->h = (uint32_t)h;
	if (f->canvas && !resize) {
		obs_scene_atomic_update(f->scene, rebuild, f);
		return NULL;
	}
	close_canvas(f);
	if (open_canvas(f))
		return NULL;
	wipe(f);
	return "canvas_failed";
}
const char *cb_formats_remove(cb_formats_t *l, const char *id)
{
	struct cb_format *f = find(l, id);
	if (!f)
		return "not_found";
	wipe(f);
	return NULL;
}
video_t *cb_formats_video(cb_formats_t *l, const char *id, bool busy)
{
	if (strcmp(id, CB_MAIN_FORMAT) == 0)
		return obs_get_video();
	struct cb_format *f = find(l, id);
	struct obs_video_info ovi;
	if (!f || !obs_get_video_info(&ovi))
		return NULL;
	if (!busy && (f->fps_num != ovi.fps_num || f->fps_den != ovi.fps_den)) {
		close_canvas(f);
		if (!open_canvas(f)) {
			wipe(f);
			return NULL;
		}
	}
	return cb_canvas_video(f->canvas);
}
obs_data_array_t *cb_formats_status(cb_formats_t *l)
{
	obs_data_array_t *a = obs_data_array_create();
	for (size_t i = 0; i < CB_MAX_FORMATS; i++) {
		struct cb_format *f = &l->item[i];
		if (!f->canvas)
			continue;
		obs_data_t *d = obs_data_create();
		obs_data_set_string(d, "id", f->id);
		obs_data_set_int(d, "width", f->w);
		obs_data_set_int(d, "height", f->h);
		obs_data_set_int(d, "missing_sources", f->missing);
		obs_data_array_push_back(a, d);
		obs_data_release(d);
	}
	return a;
}
void cb_formats_release_sources(cb_formats_t *l)
{
	for (size_t i = 0; i < CB_MAX_FORMATS; i++)
		if (l->item[i].scene)
			obs_scene_enum_items(l->item[i].scene, remove_item, NULL);
}
void cb_formats_reload_sources(cb_formats_t *l)
{
	for (size_t i = 0; i < CB_MAX_FORMATS; i++)
		if (l->item[i].scene)
			obs_scene_atomic_update(l->item[i].scene, rebuild, &l->item[i]);
}
void cb_formats_destroy(cb_formats_t *l)
{
	for (size_t i = 0; i < CB_MAX_FORMATS; i++)
		wipe(&l->item[i]);
	bfree(l);
}
static bool add_source(void *p, obs_source_t *s)
{
	if (!(obs_source_get_output_flags(s) & OBS_SOURCE_VIDEO))
		return true;
	obs_data_t *d = obs_data_create();
	obs_data_set_string(d, "id", obs_source_get_uuid(s));
	obs_data_set_string(d, "name", obs_source_get_name(s));
	obs_data_set_string(d, "kind", obs_source_get_type(s) == OBS_SOURCE_TYPE_SCENE ? "scene" : "input");
	obs_data_set_string(d, "type", obs_source_get_unversioned_id(s));
	obs_data_set_int(d, "width", obs_source_get_width(s));
	obs_data_set_int(d, "height", obs_source_get_height(s));
	obs_data_array_push_back(p, d);
	obs_data_release(d);
	return true;
}
obs_data_array_t *cb_sources_list(void)
{
	obs_data_array_t *a = obs_data_array_create();
	obs_enum_scenes(add_source, a);
	obs_enum_sources(add_source, a);
	return a;
}
static void base64(struct dstr *out, const uint8_t *in, size_t n)
{
	static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	dstr_resize(out, (n + 2) / 3 * 4);
	char *o = out->array;
	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
		*o++ = t[v >> 18];
		*o++ = t[v >> 12 & 63];
		*o++ = i + 1 < n ? t[v >> 6 & 63] : '=';
		*o++ = i + 2 < n ? t[v & 63] : '=';
	}
}
obs_data_t *cb_formats_preview(cb_formats_t *l, const char *id, uint32_t width)
{
	struct obs_video_info ovi;
	struct cb_format *f = NULL;
	if (!obs_get_video_info(&ovi))
		return NULL;
	uint32_t bw = ovi.base_width, bh = ovi.base_height;
	if (*id && strcmp(id, CB_MAIN_FORMAT) != 0) {
		f = find(l, id);
		if (!f)
			return NULL;
		bw = f->w;
		bh = f->h;
	}
	const uint32_t w = width < 64 ? 64 : width > 640 ? 640 : width;
	const uint32_t h = (uint32_t)((uint64_t)w * bh / bw);
	uint8_t *rgb = NULL;
	obs_enter_graphics();
	gs_texrender_t *tr = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
	gs_stagesurf_t *st = gs_stagesurface_create(w, h, GS_BGRA);
	if (tr && st && gs_texrender_begin(tr, w, h)) {
		struct vec4 black;
		vec4_zero(&black);
		black.w = 1.0f;
		gs_clear(GS_CLEAR_COLOR, &black, 0.0f, 0);
		gs_ortho(0.0f, (float)bw, 0.0f, (float)bh, -100.0f, 100.0f);
		cb_canvas_draw(f ? f->canvas : NULL);
		gs_texrender_end(tr);
		gs_stage_texture(st, gs_texrender_get_texture(tr));
		uint8_t *px;
		uint32_t line;
		if (gs_stagesurface_map(st, &px, &line)) {
			rgb = bmalloc((size_t)w * h * 3);
			for (uint32_t y = 0; y < h; y++)
				for (uint32_t x = 0; x < w; x++) {
					const uint8_t *s = px + (size_t)y * line + (size_t)x * 4;
					uint8_t *d = rgb + ((size_t)y * w + x) * 3;
					d[0] = s[2];
					d[1] = s[1];
					d[2] = s[0];
				}
			gs_stagesurface_unmap(st);
		}
	}
	gs_stagesurface_destroy(st);
	gs_texrender_destroy(tr);
	obs_leave_graphics();
	if (!rgb)
		return NULL;
	struct dstr b = {0};
	base64(&b, rgb, (size_t)w * h * 3);
	bfree(rgb);
	obs_data_t *d = obs_data_create();
	obs_data_set_int(d, "width", w);
	obs_data_set_int(d, "height", h);
	obs_data_set_string(d, "rgb", b.array);
	dstr_free(&b);
	return d;
}
