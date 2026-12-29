/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later
 * Unico ponto do plugin que acessa a API de canvas do libobs (instavel). */
#pragma once
#include <obs.h>
typedef struct cb_canvas cb_canvas_t;
/* O FPS e sempre o global do OBS: valor diferente faria o encoder errar o bitrate. */
cb_canvas_t *cb_canvas_create(const char *name, uint32_t w, uint32_t h, uint32_t out_w, uint32_t out_h);
void cb_canvas_destroy(cb_canvas_t *c);
obs_scene_t *cb_canvas_add_scene(cb_canvas_t *c, const char *name);
void cb_canvas_show_scene(cb_canvas_t *c, obs_scene_t *scene);
video_t *cb_canvas_video(cb_canvas_t *c);
/* Solta a referencia que o canvas guarda da cena (SCENE_REF); sem isso a cena vaza. */
void cb_canvas_remove_scene(obs_scene_t *scene);
/* Desenha o ultimo quadro do canvas, ou da saida principal se c for NULL. Exige contexto grafico. */
void cb_canvas_draw(cb_canvas_t *c);
