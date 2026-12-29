/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "canvas.h"
struct cb_canvas {
	obs_canvas_t *canvas;
};
cb_canvas_t *cb_canvas_create(const char *name, uint32_t w, uint32_t h, uint32_t out_w, uint32_t out_h)
{
	struct obs_video_info ovi;
	if (!obs_get_video_info(&ovi))
		return NULL;
	ovi.base_width = w;
	ovi.base_height = h;
	ovi.output_width = out_w;
	ovi.output_height = out_h;
	/* EPHEMERAL: nunca gravado na colecao de cenas do usuario. Sem MIX_AUDIO: nao duplica o audio. */
	obs_canvas_t *canvas = obs_canvas_create(name, &ovi, ACTIVATE | SCENE_REF | EPHEMERAL);
	if (!canvas)
		return NULL;
	if (!obs_canvas_has_video(canvas)) {
		obs_canvas_remove(canvas);
		obs_canvas_release(canvas);
		return NULL;
	}
	cb_canvas_t *c = bzalloc(sizeof(*c));
	c->canvas = canvas;
	return c;
}
void cb_canvas_destroy(cb_canvas_t *c)
{
	if (!c)
		return;
	obs_canvas_set_channel(c->canvas, 0, NULL);
	obs_canvas_remove(c->canvas);
	obs_canvas_release(c->canvas);
	bfree(c);
}
obs_scene_t *cb_canvas_add_scene(cb_canvas_t *c, const char *name)
{
	return obs_canvas_scene_create(c->canvas, name);
}
void cb_canvas_show_scene(cb_canvas_t *c, obs_scene_t *scene)
{
	obs_canvas_set_channel(c->canvas, 0, obs_scene_get_source(scene));
}
video_t *cb_canvas_video(cb_canvas_t *c)
{
	return obs_canvas_get_video(c->canvas);
}
void cb_canvas_remove_scene(obs_scene_t *scene)
{
	if (scene)
		obs_canvas_scene_remove(scene);
}
void cb_canvas_draw(cb_canvas_t *c)
{
	if (c)
		obs_render_canvas_texture_src_color_only(c->canvas);
	else
		obs_render_main_texture_src_color_only();
}
