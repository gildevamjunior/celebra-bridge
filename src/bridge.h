/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later
 * Nucleo do plugin: formatos, saidas e comandos. Nao depende da interface do OBS. */
#pragma once
#include <obs.h>
#define CB_VERSION "0.1.0"
#define CB_PROTOCOL 1
#define CB_LOG(l, f, ...) blog(l, "[celebra-bridge] " f, ##__VA_ARGS__)
typedef struct cb_bridge cb_bridge_t;
cb_bridge_t *cb_bridge_create(void);
/* Encerra as saidas, solta os canvas e libera tudo. */
void cb_bridge_destroy(cb_bridge_t *b);
/* Executa um comando JSON e devolve a resposta JSON, a liberar com bfree. */
char *cb_bridge_handle(cb_bridge_t *b, const char *request);
/* O OBS vai trocar a colecao de cenas: solta as fontes do usuario. */
void cb_bridge_release_sources(cb_bridge_t *b);
/* A nova colecao esta pronta: procura as fontes de novo. */
void cb_bridge_reload_sources(cb_bridge_t *b);
