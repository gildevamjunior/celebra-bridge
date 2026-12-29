# make linux OBS_SRC=... OBS_BUILD=... FF=...   |   make windows OBS_SRC=... OBS_WIN=<zip do OBS extraido>
SRC=src/bridge.c src/formats.c src/outputs.c src/server.c src/channel-windows.c src/channel-linux.c src/obs-compat/canvas.c
HDR=$(wildcard src/*.h src/*/*.h)
CF=-O2 -g -std=gnu11 -Wall -Wextra -I$(OBS_SRC)/libobs -I$(OBS_SRC)/frontend/api -I$(OBS_BUILD)/config -Isrc
MW=x86_64-w64-mingw32
build/host: $(SRC) tests/pulse-source.c tests/host-linux.c $(HDR)
	mkdir -p build; gcc $(CF) $(filter %.c,$^) $(OBS_SRC)/deps/glad/src/glad_egl.c -I$(OBS_SRC)/deps/glad/include -rdynamic -o $@ -L$(OBS_BUILD)/libobs -lobs -lX11 -lEGL -ldl -lm -lpthread -Wl,-rpath,$(OBS_BUILD)/libobs:$(FF)/lib
build/celebra-bridge.dll: $(SRC) src/plugin-main.c $(HDR)
	mkdir -p build; for d in obs obs-frontend-api; do gendef - $(OBS_WIN)/bin/64bit/$$d.dll > build/$$d.def; $(MW)-dlltool -d build/$$d.def -l build/lib$$d.a -D $$d.dll; done
	$(MW)-gcc $(CF) -include src/mingw-compat.h -shared -static -o $@ $(filter %.c,$^) -Lbuild -lobs -lobs-frontend-api -lbcrypt -ladvapi32 -lpthread
linux: build/host
windows: build/celebra-bridge.dll
