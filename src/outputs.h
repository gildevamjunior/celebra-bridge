/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <obs.h>
#define CB_MAX_OUTPUTS 8
enum cb_state { CB_STOPPED, CB_CONNECTING, CB_LIVE, CB_RECONNECTING, CB_STOPPING, CB_FAILED };
typedef struct cb_outputs cb_outputs_t;
/* Todas as funcoes sao chamadas com a trava do cb_bridge. */
cb_outputs_t *cb_outputs_create(void);
void cb_outputs_destroy(cb_outputs_t *o);
/* Devolve NULL se iniciou, ou o codigo do erro. */
const char *cb_outputs_start(cb_outputs_t *o, obs_data_t *cfg, const char *format, video_t *video);
const char *cb_outputs_stop(cb_outputs_t *o, const char *id);
bool cb_outputs_format_busy(cb_outputs_t *o, const char *format);
bool cb_outputs_any_active(cb_outputs_t *o);
obs_data_array_t *cb_outputs_status(cb_outputs_t *o);
/* A cada meio segundo: mede a taxa, libera o que terminou e refaz conexoes perdidas. */
void cb_outputs_tick(cb_outputs_t *o);
obs_data_array_t *cb_encoders_list(void);
