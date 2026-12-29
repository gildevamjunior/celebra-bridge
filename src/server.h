/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later
 * Canal local com o CELEBRA: uma linha JSON por pedido e uma por resposta, um cliente por vez.
 *
 * O endereco e sorteado a cada execucao e gravado, com um token, em um arquivo que so o usuario le:
 *   Windows: %LOCALAPPDATA%\Celebra\bridge.json      Linux: $XDG_RUNTIME_DIR/celebra-bridge.json
 * CELEBRA_BRIDGE_FILE troca o caminho, para testes. O primeiro pedido precisa ser {"token": "..."}. */
#pragma once
typedef struct cb_server cb_server_t;
typedef char *(*cb_handler_t)(void *param, const char *request);
cb_server_t *cb_server_start(cb_handler_t handler, void *param);
void cb_server_stop(cb_server_t *s);
