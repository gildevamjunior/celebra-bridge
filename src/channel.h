/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later
 * O que muda entre os sistemas: named pipe no Windows, socket Unix no Linux. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
typedef struct cb_channel cb_channel_t;
cb_channel_t *cb_channel_open(const char *name);
const char *cb_channel_address(cb_channel_t *c);
/* Espera um cliente. Devolve false depois de cb_channel_cancel. */
bool cb_channel_accept(cb_channel_t *c);
/* Le o que houver; 0 ou negativo quando a conexao acabou. */
long cb_channel_read(cb_channel_t *c, char *buf, size_t max);
bool cb_channel_write(cb_channel_t *c, const char *buf, size_t n);
void cb_channel_hangup(cb_channel_t *c);
/* Destrava accept, read e write; pode vir de outra thread. */
void cb_channel_cancel(cb_channel_t *c);
void cb_channel_close(cb_channel_t *c);
char *cb_channel_info_path(void);
bool cb_random_hex(char *out, size_t bytes);
/* Grava de uma vez, em arquivo que so o usuario atual pode ler. */
bool cb_write_private(const char *path, const char *text);
