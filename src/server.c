/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later */
#include "server.h"
#include "bridge.h"
#include "channel.h"
#include <util/dstr.h>
#include <util/platform.h>
#include <util/threading.h>
#include <string.h>
#define MAX_REQUEST (256 * 1024)
struct cb_server {
	cb_handler_t handler;
	void *param;
	cb_channel_t *channel;
	char token[65];
	char *file;
	pthread_t thread;
};
static bool same_token(const char *a, const char *b)
{
	const size_t n = strlen(b);
	unsigned char d = strlen(a) != n;
	for (size_t i = 0; i < n && a[i]; i++)
		d |= (unsigned char)(a[i] ^ b[i]);
	return d == 0;
}
/* Devolve false quando a conexao deve ser fechada. */
static bool answer(struct cb_server *s, const char *line, bool *trusted)
{
	if (!*trusted) {
		obs_data_t *d = obs_data_create_from_json(line);
		*trusted = d && same_token(obs_data_get_string(d, "token"), s->token);
		obs_data_release(d);
		const char *r = *trusted ? "{\"ok\":true}\n" : "{\"ok\":false,\"error\":\"unauthorized\"}\n";
		return cb_channel_write(s->channel, r, strlen(r)) && *trusted;
	}
	char *r = s->handler(s->param, line);
	struct dstr out = {0};
	/* O JSON do libobs vem formatado; quebras dentro de textos chegam escapadas. */
	dstr_copy(&out, r);
	bfree(r);
	size_t k = 0;
	for (size_t i = 0; i < out.len; i++)
		if (out.array[i] != '\n' && out.array[i] != '\r')
			out.array[k++] = out.array[i];
	out.array[k++] = '\n';
	const bool ok = cb_channel_write(s->channel, out.array, k);
	dstr_free(&out);
	return ok;
}
static void serve_client(struct cb_server *s)
{
	char *buf = bmalloc(MAX_REQUEST + 1);
	size_t used = 0;
	bool trusted = false, open = true;
	while (open) {
		const long n = cb_channel_read(s->channel, buf + used, MAX_REQUEST - used);
		if (n <= 0)
			break;
		used += (size_t)n;
		char *nl;
		while (open && (nl = memchr(buf, '\n', used)) != NULL) {
			*nl = 0;
			open = answer(s, buf, &trusted);
			const size_t len = (size_t)(nl - buf) + 1;
			used -= len;
			memmove(buf, buf + len, used);
		}
		if (used == MAX_REQUEST)
			break;
	}
	/* O buffer pode ter guardado uma chave de transmissao. */
	memset(buf, 0, MAX_REQUEST);
	bfree(buf);
}
static void *loop(void *p)
{
	struct cb_server *s = p;
	os_set_thread_name("celebra-bridge: canal");
	while (cb_channel_accept(s->channel)) {
		serve_client(s);
		cb_channel_hangup(s->channel);
	}
	return NULL;
}
cb_server_t *cb_server_start(cb_handler_t handler, void *param)
{
	struct cb_server *s = bzalloc(sizeof(*s));
	s->handler = handler;
	s->param = param;
	char name[33];
	s->file = cb_channel_info_path();
	if (s->file && cb_random_hex(s->token, 32) && cb_random_hex(name, 16))
		s->channel = cb_channel_open(name);
	if (s->channel) {
		obs_data_t *d = obs_data_create();
		obs_data_set_int(d, "protocol", CB_PROTOCOL);
		obs_data_set_string(d, "address", cb_channel_address(s->channel));
		obs_data_set_string(d, "token", s->token);
		const bool saved = cb_write_private(s->file, obs_data_get_json(d));
		obs_data_release(d);
		if (saved && pthread_create(&s->thread, NULL, loop, s) == 0) {
			CB_LOG(LOG_INFO, "canal local aberto");
			return s;
		}
		cb_channel_close(s->channel);
	}
	CB_LOG(LOG_ERROR, "o canal local nao abriu; o CELEBRA nao vai encontrar este OBS");
	bfree(s->file);
	bfree(s);
	return NULL;
}
void cb_server_stop(cb_server_t *s)
{
	if (!s)
		return;
	cb_channel_cancel(s->channel);
	pthread_join(s->thread, NULL);
	/* Outro OBS pode ter gravado o arquivo depois deste. */
	obs_data_t *d = obs_data_create_from_json_file(s->file);
	if (d && strcmp(obs_data_get_string(d, "token"), s->token) == 0)
		os_unlink(s->file);
	obs_data_release(d);
	cb_channel_close(s->channel);
	bfree(s->file);
	bfree(s);
}
