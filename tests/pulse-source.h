/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <obs.h>
void cb_pulse_register(void);
/* Fonte de teste: flash branco e bipe no mesmo instante, a cada 2 s, para medir sincronismo. */
obs_source_t *cb_pulse_create(const char *name, uint32_t w, uint32_t h, uint32_t color, bool audio);
