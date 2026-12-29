/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later. Usado no desenvolvimento e nos testes. */
#ifndef _WIN32
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include "channel.h"
struct cb_channel {
	struct sockaddr_un addr;
	int listener, client, stop[2];
};
static const char *run_dir(void)
{
	const char *d = getenv("XDG_RUNTIME_DIR");
	return d && *d ? d : "/tmp";
}
cb_channel_t *cb_channel_open(const char *name)
{
	cb_channel_t *c = bzalloc(sizeof(*c));
	c->client = -1;
	c->addr.sun_family = AF_UNIX;
	snprintf(c->addr.sun_path, sizeof(c->addr.sun_path), "%s/celebra-%s.sock", run_dir(), name);
	c->listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	const bool piped = pipe2(c->stop, O_CLOEXEC) == 0;
	const mode_t old = umask(077);
	const bool ok = piped && c->listener >= 0 && bind(c->listener, (struct sockaddr *)&c->addr, sizeof(c->addr)) == 0 &&
			listen(c->listener, 1) == 0;
	umask(old);
	if (ok)
		return c;
	if (c->listener >= 0)
		close(c->listener);
	if (piped) {
		close(c->stop[0]);
		close(c->stop[1]);
	}
	bfree(c);
	return NULL;
}
const char *cb_channel_address(cb_channel_t *c) { return c->addr.sun_path; }
static bool wait_for(cb_channel_t *c, int fd, short ev)
{
	struct pollfd p[2] = {{c->stop[0], POLLIN, 0}, {fd, ev, 0}};
	while (poll(p, 2, -1) < 0)
		if (errno != EINTR)
			return false;
	return !p[0].revents;
}
bool cb_channel_accept(cb_channel_t *c)
{
	while (wait_for(c, c->listener, POLLIN)) {
		c->client = accept4(c->listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
		if (c->client >= 0)
			return true;
	}
	return false;
}
long cb_channel_read(cb_channel_t *c, char *buf, size_t max)
{
	return wait_for(c, c->client, POLLIN) ? (long)recv(c->client, buf, max, 0) : -1;
}
bool cb_channel_write(cb_channel_t *c, const char *buf, size_t n)
{
	while (n) {
		if (!wait_for(c, c->client, POLLOUT))
			return false;
		const ssize_t k = send(c->client, buf, n, MSG_NOSIGNAL);
		if (k < 0 && (errno == EAGAIN || errno == EINTR))
			continue;
		if (k <= 0)
			return false;
		buf += k;
		n -= (size_t)k;
	}
	return true;
}
void cb_channel_hangup(cb_channel_t *c)
{
	close(c->client);
	c->client = -1;
}
void cb_channel_cancel(cb_channel_t *c)
{
	if (write(c->stop[1], "x", 1) < 0)
		return;
}
void cb_channel_close(cb_channel_t *c)
{
	close(c->listener);
	close(c->stop[0]);
	close(c->stop[1]);
	unlink(c->addr.sun_path);
	bfree(c);
}
char *cb_channel_info_path(void)
{
	const char *f = getenv("CELEBRA_BRIDGE_FILE");
	struct dstr s = {0};
	if (f && *f)
		dstr_copy(&s, f);
	else
		dstr_printf(&s, "%s/celebra-bridge.json", run_dir());
	return s.array;
}
bool cb_random_hex(char *out, size_t bytes)
{
	unsigned char b[32];
	if (bytes > sizeof(b) || getrandom(b, bytes, 0) != (ssize_t)bytes)
		return false;
	for (size_t i = 0; i < bytes; i++)
		snprintf(out + i * 2, 3, "%02x", b[i]);
	return true;
}
bool cb_write_private(const char *path, const char *text)
{
	struct dstr tmp = {0};
	dstr_printf(&tmp, "%s.%d.tmp", path, (int)getpid());
	unlink(tmp.array);
	const int f = open(tmp.array, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
	const size_t n = strlen(text);
	bool ok = f >= 0 && write(f, text, n) == (ssize_t)n;
	if (f >= 0)
		close(f);
	ok = ok && rename(tmp.array, path) == 0;
	dstr_free(&tmp);
	return ok;
}
#endif
