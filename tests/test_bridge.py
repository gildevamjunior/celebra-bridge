#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Teste de ponta a ponta em Linux: libobs real, plugin, canal local e servidores RTMP locais.

Uso: MEDIAMTX=/caminho/mediamtx xvfb-run -a python3 -I tests/test_bridge.py
"""
import base64, json, os, pathlib, signal, socket, subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parent.parent
KEY = "CHAVE-SECRETA"
QUEDA = int(os.environ.get("QUEDA", "40"))  # acima de 20 s passa de um ciclo de tentativas do libobs


class Client:
    def __init__(self, info, token=None):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.settimeout(15)
        self.s.connect(info["address"])
        self.f = self.s.makefile("rwb")
        self.n = 0
        self.auth = self.send({"token": info["token"] if token is None else token})

    def send(self, d):
        self.f.write(json.dumps(d).encode() + b"\n")
        self.f.flush()
        line = self.f.readline()
        return json.loads(line) if line else None

    def __call__(self, cmd, **k):
        self.n += 1
        r = self.send({"id": self.n, "cmd": cmd, **k})
        assert r["id"] == self.n, r
        return r

    def out(self, i):
        return next((o for o in self("status")["data"]["outputs"] if o["id"] == i), None)

    def until(self, i, state, limit):
        end = time.time() + limit
        while time.time() < end:
            o = self.out(i)
            if o and o["state"] == state:
                return o
            time.sleep(0.2)
        raise AssertionError(f"{i} devia estar {state}: {o}")


def server(d, port):
    c = d / f"{port}.yml"
    c.write_text((ROOT / "tests/mediamtx.yml").read_text().replace("19350", str(port)).replace("./rec", f"{d}/rec-{port}"))
    p = subprocess.Popen([os.environ["MEDIAMTX"], str(c)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, cwd=d)
    for _ in range(100):
        with socket.socket() as s:
            if s.connect_ex(("127.0.0.1", port)) == 0:
                return p
        time.sleep(0.05)
    raise AssertionError("servidor RTMP nao abriu")


def ok(r):
    assert r["ok"], r
    return r.get("data")


def err(r, code):
    assert not r["ok"] and r["error"] == code, (r, code)


def pixel(p, x, y):
    b = base64.b64decode(p["rgb"])
    i = (int(y * p["height"]) * p["width"] + int(x * p["width"])) * 3
    return tuple(b[i : i + 3])


def near(a, b):
    return all(abs(x - y) < 40 for x, y in zip(a, b))


def main():
    d = pathlib.Path(tempfile.mkdtemp(prefix="celebra-bridge-"))
    info_file = d / "bridge.json"
    log = open(d / "obs.log", "wb")
    host = subprocess.Popen([str(ROOT / "build/host")], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log,
                            env={**os.environ, "CELEBRA_BRIDGE_FILE": str(info_file)}, text=True)
    servers = {}
    out = []
    try:
        while (l := host.stdout.readline().strip()) != "pronto":
            assert l or host.poll() is None, f"o OBS de teste saiu: {host.poll()}"
            out.append(l)
        info = json.loads(info_file.read_text())
        assert info_file.stat().st_mode & 0o77 == 0
        assert Client(info, "errado").auth == {"ok": False, "error": "unauthorized"}
        c = Client(info)
        assert c.auth["ok"]
        print("canal: token errado recusado, token certo aceito")

        h = ok(c("hello"))
        assert h["protocol"] == 1 and [e["id"] for e in h["encoders"]] == ["obs_x264"], h
        src = {s["name"]: s for s in ok(c("sources"))["sources"]}
        cam, txt = src["Camera de teste"]["id"], src["Texto de teste"]["id"]
        assert src["Cena principal"]["kind"] == "scene"

        fmt = {"id": "vertical", "width": 360, "height": 640, "items": [
            {"source": cam, "x": 0, "y": 0, "w": 360, "h": 320, "fit": "cover"},
            {"source": txt, "x": 0, "y": 480, "w": 360, "h": 90, "fit": "contain"},
            {"source": "inexistente", "x": 0, "y": 0, "w": 9, "h": 9}]}
        ok(c("format.apply", config=fmt))
        assert ok(c("status"))["formats"][0]["missing_sources"] == 1
        fmt["items"].pop()
        ok(c("format.apply", config=fmt))
        err(c("format.apply", config={**fmt, "id": "main"}), "invalid")
        err(c("format.apply", config={**fmt, "width": 7}), "invalid")

        def composed():
            for _ in range(40):  # o pulso fica branco 100 ms a cada 2 s
                p = ok(c("preview", target="vertical", width=180))
                a = pixel(p, .5, .25), pixel(p, .5, .6), pixel(p, .5, .82), pixel(p, .02, .02)
                if near(a[0], (0xC0, 0x20, 0x20)) or near(a[0], (0x20, 0x20, 0xC0)):
                    return p, a
                time.sleep(0.1)
            raise AssertionError(a)

        p, a = composed()
        assert (p["width"], p["height"]) == (180, 320)
        assert near(a[3], a[0]), "a camera devia cobrir a area inteira"
        assert near(a[1], (0, 0, 0)), "entre as fontes devia haver fundo preto"
        assert near(a[2], (0x20, 0xC0, 0x20)), a
        m = ok(c("preview", target="main", width=160))
        assert (m["width"], m["height"]) == (160, 90)
        err(c("preview", target="nada", width=160), "not_found")
        print("formato vertical: composicao propria conferida pixel a pixel")

        servers = {q: server(d, q) for q in (19361, 19362, 19363)}

        def start(i, port, f, **k):
            return c("output.start", config={"id": i, "server": f"rtmp://127.0.0.1:{port}/live", "key": KEY + i,
                                             "format": f, "bitrate": 1200, "encoder": "auto", **k})
        err(start("x", 19361, "nada"), "format_missing")
        err(start("x", 19361, "main", server="http://a"), "invalid")
        for i, q, f in (("a", 19361, "main"), ("b", 19362, "main"), ("v", 19363, "vertical")):
            ok(start(i, q, f))
        err(start("a", 19361, "main"), "already_active")
        for i in "abv":
            c.until(i, "live", 10)
        err(c("format.apply", config={**fmt, "width": 400}), "busy")
        err(c("format.remove", target="vertical"), "busy")
        time.sleep(5)
        s = {i: c.out(i) for i in "abv"}
        assert all(900 < o["kbps"] < 1700 for o in s.values()), s
        encoders = sum("celebra_video_" in l and "encoder" in l.lower() and "created" in l for l in (d / "obs.log").read_text(errors="replace").splitlines())
        print("tres destinos no ar:", {i: round(o["kbps"]) for i, o in s.items()}, "encoders de video criados:", encoders)

        # Falha isolada, por mais tempo que um ciclo inteiro de tentativas do libobs.
        servers[19361].send_signal(signal.SIGKILL); servers[19361].wait()
        c.until("a", "reconnecting", 10)
        before = {i: c.out(i)["frames"] for i in "bv"}
        t = time.time()
        fmt["items"][1]["y"] = 400
        ok(c("format.apply", config=fmt))  # mudar a composicao no ar
        time.sleep(QUEDA)
        assert c.out("a")["state"] == "reconnecting"
        servers[19361] = server(d, 19361)
        r = time.time()
        a = c.until("a", "live", 15)
        back = time.time() - r
        for i in "bv":
            o = c.out(i)
            got = (o["frames"] - before[i]) / (time.time() - t)
            assert o["state"] == "live" and o["dropped"] == 0 and o["reconnects"] == 0 and got > 29, (o, got)
        assert a["reconnects"] >= 1
        print(f"queda de {QUEDA} s em um destino: voltou em {back:.1f} s; os outros dois seguiram sem perder quadros")

        # Troca de colecao de cenas: fontes soltas e reencontradas.
        for w, green in (("limpar", False), ("recarregar", True)):
            host.stdin.write(w + "\n"); host.stdin.flush(); assert host.stdout.readline().strip() == "feito"
            time.sleep(0.3)
            p = ok(c("preview", target="vertical", width=180))
            assert near(pixel(p, .5, .695), (0x20, 0xC0, 0x20)) == green
        print("troca de colecao de cenas: formato esvaziado e refeito, sem sair do ar")

        c2 = None
        c.s.close()
        c.f.close()  # o CELEBRA fechou; as transmissoes continuam
        time.sleep(1)
        c = Client(info)
        assert all(c.out(i)["state"] == "live" for i in "abv")
        ok(c("output.stop", target="a"))
        c.until("a", "stopped", 10)
        assert c.out("b")["state"] == c.out("v")["state"] == "live"
        err(c("output.stop", target="zz"), "not_found")
        servers[19361].kill(); servers[19361].wait()
        ok(start("a", 19361, "main"))
        o = c.until("a", "failed", 15)
        assert o["error"] == "connect_failed", o
        print("parada isolada, destino recusado e reabertura do CELEBRA: ok")

        t = time.time()
        rest = host.communicate(timeout=20)[0]  # sair com dois destinos no ar
        assert host.returncode == 0, host.returncode
        print(f"encerramento em {time.time() - t:.1f} s:", rest.strip().splitlines()[-1])
        assert not info_file.exists()
        text = (d / "obs.log").read_text(errors="replace") + rest
        assert KEY not in text, "chave de transmissao no log"
        assert int(rest.split("vazamentos")[1]) <= int(os.environ.get("VAZAMENTOS_BASE", "2")), rest[-200:]
        print("chaves ausentes do log. TUDO CERTO")
    except BaseException:
        print("log em", d / "obs.log", file=sys.stderr)
        raise
    finally:
        for p in [*servers.values(), host]:
            if p.poll() is None:
                p.kill()


main()
