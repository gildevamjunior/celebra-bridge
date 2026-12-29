/* Celebra Bridge - SPDX-License-Identifier: GPL-2.0-or-later */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <stdio.h>
#include "channel.h"
struct cb_channel {
	char address[64];
	HANDLE pipe, stop, io;
};
/* Acesso total so para o usuario atual, mesmo que o OBS rode como administrador. */
static PSECURITY_DESCRIPTOR only_me(void)
{
	HANDLE t;
	BYTE buf[256];
	DWORD n = 0;
	LPWSTR sid = NULL;
	PSECURITY_DESCRIPTOR sd = NULL;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t))
		return NULL;
	if (GetTokenInformation(t, TokenUser, buf, sizeof(buf), &n) &&
	    ConvertSidToStringSidW(((TOKEN_USER *)buf)->User.Sid, &sid)) {
		wchar_t sddl[256];
		_snwprintf(sddl, 256, L"D:P(A;;GA;;;%ls)", sid);
		sddl[255] = 0;
		ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, NULL);
		LocalFree(sid);
	}
	CloseHandle(t);
	return sd;
}
cb_channel_t *cb_channel_open(const char *name)
{
	PSECURITY_DESCRIPTOR sd = only_me();
	if (!sd)
		return NULL;
	SECURITY_ATTRIBUTES sa = {sizeof(sa), sd, FALSE};
	cb_channel_t *c = bzalloc(sizeof(*c));
	snprintf(c->address, sizeof(c->address), "\\\\.\\pipe\\celebra-%s", name);
	c->pipe = CreateNamedPipeA(c->address, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
				   PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 20, 1 << 16, 0, &sa);
	LocalFree(sd);
	c->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
	c->io = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (c->pipe != INVALID_HANDLE_VALUE && c->stop && c->io)
		return c;
	cb_channel_close(c);
	return NULL;
}
const char *cb_channel_address(cb_channel_t *c) { return c->address; }
/* Conclui uma operacao pendente, ou a cancela se o plugin estiver encerrando. */
static bool complete(cb_channel_t *c, OVERLAPPED *o, DWORD *n)
{
	HANDLE h[2] = {c->stop, c->io};
	const bool stopped = WaitForMultipleObjects(2, h, FALSE, INFINITE) == WAIT_OBJECT_0;
	if (stopped)
		CancelIoEx(c->pipe, o);
	return GetOverlappedResult(c->pipe, o, n, TRUE) && !stopped;
}
static bool stopping(cb_channel_t *c) { return WaitForSingleObject(c->stop, 0) == WAIT_OBJECT_0; }
bool cb_channel_accept(cb_channel_t *c)
{
	while (!stopping(c)) {
		OVERLAPPED o = {0};
		DWORD n = 0;
		o.hEvent = c->io;
		ResetEvent(c->io);
		if (ConnectNamedPipe(c->pipe, &o))
			return true;
		const DWORD e = GetLastError();
		if (e == ERROR_PIPE_CONNECTED)
			return true;
		if (e == ERROR_IO_PENDING && complete(c, &o, &n))
			return true;
		DisconnectNamedPipe(c->pipe);
		WaitForSingleObject(c->stop, 100);
	}
	return false;
}
long cb_channel_read(cb_channel_t *c, char *buf, size_t max)
{
	OVERLAPPED o = {0};
	DWORD n = 0;
	o.hEvent = c->io;
	ResetEvent(c->io);
	if (!ReadFile(c->pipe, buf, (DWORD)max, NULL, &o) && GetLastError() != ERROR_IO_PENDING)
		return -1;
	return complete(c, &o, &n) ? (long)n : -1;
}
bool cb_channel_write(cb_channel_t *c, const char *buf, size_t len)
{
	while (len) {
		OVERLAPPED o = {0};
		DWORD n = 0;
		o.hEvent = c->io;
		ResetEvent(c->io);
		if (!WriteFile(c->pipe, buf, (DWORD)len, NULL, &o) && GetLastError() != ERROR_IO_PENDING)
			return false;
		if (!complete(c, &o, &n) || !n)
			return false;
		buf += n;
		len -= n;
	}
	return true;
}
void cb_channel_hangup(cb_channel_t *c)
{
	/* DisconnectNamedPipe descarta o que o cliente ainda nao leu: espera, por no maximo 1 s, ele fechar. */
	char skip[256];
	OVERLAPPED o = {0};
	DWORD n = 0;
	o.hEvent = c->io;
	ResetEvent(c->io);
	if (ReadFile(c->pipe, skip, sizeof(skip), NULL, &o) || GetLastError() == ERROR_IO_PENDING) {
		HANDLE h[2] = {c->stop, c->io};
		if (WaitForMultipleObjects(2, h, FALSE, 1000) != WAIT_OBJECT_0 + 1)
			CancelIoEx(c->pipe, &o);
		GetOverlappedResult(c->pipe, &o, &n, TRUE);
	}
	DisconnectNamedPipe(c->pipe);
}
void cb_channel_cancel(cb_channel_t *c) { SetEvent(c->stop); }
void cb_channel_close(cb_channel_t *c)
{
	if (c->pipe != INVALID_HANDLE_VALUE)
		CloseHandle(c->pipe);
	if (c->stop)
		CloseHandle(c->stop);
	if (c->io)
		CloseHandle(c->io);
	bfree(c);
}
static char *env_utf8(const wchar_t *name)
{
	wchar_t v[MAX_PATH];
	char *out = NULL;
	const DWORD n = GetEnvironmentVariableW(name, v, MAX_PATH);
	if (n && n < MAX_PATH)
		os_wcs_to_utf8_ptr(v, n, &out);
	return out;
}
char *cb_channel_info_path(void)
{
	char *p = env_utf8(L"CELEBRA_BRIDGE_FILE");
	if (p)
		return p;
	p = env_utf8(L"LOCALAPPDATA");
	if (!p)
		return NULL;
	struct dstr s = {0};
	dstr_printf(&s, "%s\\Celebra", p);
	bfree(p);
	os_mkdirs(s.array);
	dstr_cat(&s, "\\bridge.json");
	return s.array;
}
bool cb_random_hex(char *out, size_t bytes)
{
	unsigned char b[32];
	if (bytes > sizeof(b) || BCryptGenRandom(NULL, b, (ULONG)bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
		return false;
	for (size_t i = 0; i < bytes; i++)
		snprintf(out + i * 2, 3, "%02x", b[i]);
	return true;
}
bool cb_write_private(const char *path, const char *text)
{
	PSECURITY_DESCRIPTOR sd = only_me();
	SECURITY_ATTRIBUTES sa = {sizeof(sa), sd, FALSE};
	struct dstr tmp = {0};
	wchar_t *wt = NULL, *wp = NULL;
	bool ok = false;
	dstr_printf(&tmp, "%s.%lu.tmp", path, GetCurrentProcessId());
	os_utf8_to_wcs_ptr(tmp.array, 0, &wt);
	os_utf8_to_wcs_ptr(path, 0, &wp);
	if (sd && wt && wp) {
		/* Um arquivo que ja existisse manteria a permissao antiga. */
		DeleteFileW(wt);
		HANDLE f = CreateFileW(wt, GENERIC_WRITE, 0, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
		if (f != INVALID_HANDLE_VALUE) {
			DWORD n = 0;
			const DWORD len = (DWORD)strlen(text);
			ok = WriteFile(f, text, len, &n, NULL) && n == len;
			CloseHandle(f);
			ok = ok && MoveFileExW(wt, wp, MOVEFILE_REPLACE_EXISTING);
			if (!ok)
				DeleteFileW(wt);
		}
	}
	if (sd)
		LocalFree(sd);
	bfree(wt);
	bfree(wp);
	dstr_free(&tmp);
	return ok;
}
#endif
