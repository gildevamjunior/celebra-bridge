/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <obs.h>
#define CB_MAX_FORMATS 4
#define CB_MAIN_FORMAT "main"
typedef struct cb_formats cb_formats_t;
cb_formats_t *cb_formats_create(void);
void cb_formats_destroy(cb_formats_t *f);
/* Cria ou atualiza um formato. `busy`: ha saida no ar, entao o tamanho nao pode mudar. */
const char *cb_formats_apply(cb_formats_t *f, obs_data_t *cfg, bool busy);
const char *cb_formats_remove(cb_formats_t *f, const char *id);
/* Video do formato, ou NULL se ele nao existir. Refaz o canvas parado se o FPS do OBS mudou. */
video_t *cb_formats_video(cb_formats_t *f, const char *id, bool busy);
obs_data_array_t *cb_formats_status(cb_formats_t *f);
void cb_formats_release_sources(cb_formats_t *f);
void cb_formats_reload_sources(cb_formats_t *f);
obs_data_array_t *cb_sources_list(void);
/* Imagem RGB24 em base64 do ultimo quadro. `id` NULL ou "main" e a saida principal. */
obs_data_t *cb_formats_preview(cb_formats_t *f, const char *id, uint32_t width);
