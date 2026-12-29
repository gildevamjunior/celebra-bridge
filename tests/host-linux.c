/* SPDX-License-Identifier: GPL-2.0-or-later
 * libobs sem interface com o plugin dentro. Cria duas fontes de teste e obedece ao canal local ate a entrada
 * padrao fechar. "limpar" e "recarregar" imitam a troca de colecao de cenas. */
#include <obs.h>
#include <obs-nix-platform.h>
#include <X11/Xlib.h>
#include <stdio.h>
#include <string.h>
#include "../src/bridge.h"
#include "../src/server.h"
#include "pulse-source.h"
static char *handle(void *p, const char *q) { return cb_bridge_handle(p, q); }
/* Todo o log do OBS vai para a saida de erro, onde o teste procura chaves vazadas. */
static void to_stderr(int level, const char *f, va_list a, void *p)
{
	(void)level;
	(void)p;
	vfprintf(stderr, f, a);
	fputc('\n', stderr);
}
int main(void)
{
	base_set_log_handler(to_stderr, NULL);
	const char *b = getenv("OBS_BUILD"), *s = getenv("OBS_SRC");
	char p[512], d[512];
	obs_set_nix_platform(OBS_NIX_PLATFORM_X11_EGL);
	obs_set_nix_platform_display(XOpenDisplay(0));
	if (!obs_startup("pt-BR", "/tmp/celebra-cfg", 0))
		return 1;
	snprintf(d, 512, "%s/libobs/data/", s);
	obs_add_data_path(d);
	struct obs_audio_info ai = {48000, SPEAKERS_STEREO};
	obs_reset_audio(&ai);
	snprintf(p, 512, "%s/libobs-opengl/libobs-opengl.so", b);
	struct obs_video_info m = {.graphics_module = p, .fps_num = 30, .fps_den = 1, .base_width = 1280, .base_height = 720,
				   .output_width = 640, .output_height = 360, .output_format = VIDEO_FORMAT_NV12,
				   .gpu_conversion = true, .colorspace = VIDEO_CS_709, .range = VIDEO_RANGE_PARTIAL,
				   .scale_type = OBS_SCALE_BICUBIC};
	if (obs_reset_video(&m))
		return 2;
	const char *mods[] = {"rtmp-services", "obs-x264", "obs-ffmpeg", "obs-outputs"};
	for (int i = 0; i < 4; i++) {
		char q[512];
		obs_module_t *o;
		snprintf(q, 512, "%s/plugins/%s/%s.so", b, mods[i], mods[i]);
		snprintf(d, 512, "%s/plugins/%s/data", s, mods[i]);
		if (obs_open_module(&o, q, d) || !obs_init_module(o))
			return 3;
	}
	cb_pulse_register();
	obs_source_t *cam = cb_pulse_create("Camera de teste", 1280, 720, 0xFF2020C0, true);
	obs_source_t *txt = cb_pulse_create("Texto de teste", 400, 100, 0xFF20C020, false);
	obs_scene_t *scene = obs_scene_create("Cena principal");
	obs_scene_add(scene, cam);
	obs_set_output_source(0, obs_scene_get_source(scene));
	cb_bridge_t *br = cb_bridge_create();
	cb_server_t *sv = cb_server_start(handle, br);
	if (!sv)
		return 4;
	puts("pronto");
	fflush(stdout);
	char line[64];
	while (fgets(line, sizeof(line), stdin)) {
		if (strncmp(line, "limpar", 6) == 0)
			cb_bridge_release_sources(br);
		if (strncmp(line, "recarregar", 10) == 0)
			cb_bridge_reload_sources(br);
		puts("feito");
		fflush(stdout);
	}
	cb_server_stop(sv);
	cb_bridge_destroy(br);
	obs_set_output_source(0, NULL);
	/* O canvas principal guarda uma referencia das cenas publicas. */
	obs_source_remove(obs_scene_get_source(scene));
	obs_scene_release(scene);
	obs_source_release(cam);
	obs_source_release(txt);
	obs_shutdown();
	printf("vazamentos %ld\n", bnum_allocs());
	return 0;
}
