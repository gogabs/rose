"""Testa o sd_rose falando o protocolo como o Speech Dispatcher faria.

    python3 speechd/test_module.py build/linux/sd_rose data/pt-BR

Roda no Linux (ou WSL). Confere INIT, AUDIO, SET, SPEAK com marcas,
áudio do servidor (escapado), STOP no meio da fala, CHAR, KEY, LIST VOICES
e QUIT.
"""
import os
import subprocess
import sys
import time


class Mod:
    def __init__(self, exe, data):
        env = dict(os.environ, ROSE_DATA=data)
        self.p = subprocess.Popen([exe, "/nao/existe.conf"], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, env=env)

    def send(self, s):
        self.p.stdin.write(s.encode())
        self.p.stdin.flush()

    def line(self):
        b = self.p.stdout.readline()
        if not b:
            raise EOFError("módulo fechou")
        return b

    def reply(self):
        """lê até uma linha com espaço na posição 3"""
        out = []
        while True:
            l = self.line().decode().rstrip("\n")
            out.append(l)
            if len(l) < 4 or l[3] == " ":
                return out

    def event(self):
        """um evento: ("audio", amostras) | ("mark", nome) | (código, texto)"""
        l = self.line()
        if l.startswith(b"705-"):
            hdr = {}
            while not l.startswith(b"705-AUDIO"):
                k, v = l[4:].decode().strip().split("=")
                hdr[k] = int(v)
                l = self.line()
            # depois do NUL vem o áudio escapado, até "\n705 AUDIO\n"
            raw = l[len(b"705-AUDIO") + 1:]
            while not raw.endswith(b"\n") or not self._peek_end():
                raw += self.line()
            data = bytearray()
            i, body = 0, raw[:-1]
            while i < len(body):
                c = body[i]
                if c == 0x7D:
                    data.append(body[i + 1] ^ 0x20)
                    i += 2
                else:
                    data.append(c)
                    i += 1
            assert len(data) == hdr["num_samples"] * 2, (len(data), hdr)
            return ("audio", hdr["num_samples"])
        if l.startswith(b"700-"):
            name = l[4:].decode().strip()
            assert self.line() == b"700 INDEX MARK\n"
            return ("mark", name)
        if l.startswith(b"706-"):
            name = l[4:].decode().strip()
            assert self.line() == b"706 ICON\n"
            return ("icon", name)
        s = l.decode().strip()
        return (s[:3], s)

    def _peek_end(self):
        nxt = self.line()
        if nxt == b"705 AUDIO\n":
            return True
        self._pend = nxt  # não acontece: o escape garante que não há LF no meio
        raise AssertionError("LF cru dentro do áudio")

    def until_end(self):
        evs = []
        while True:
            e = self.event()
            evs.append(e)
            if e[0] in ("702", "703", "704"):
                return evs


def block(m, cmd, lines):
    m.send(cmd + "\n")
    r1 = m.reply()
    m.send("".join(l + "\n" for l in lines) + ".\n")
    r2 = m.reply()
    return r1, r2


def main():
    exe, data = sys.argv[1], sys.argv[2]
    m = Mod(exe, data)
    falhas = 0

    def ok(cond, nome):
        nonlocal falhas
        print(("ok    " if cond else "FALHA ") + nome)
        falhas += not cond

    m.send("INIT\n")
    r = m.reply()
    ok(r[-1] == "299 OK LOADED SUCCESSFULLY", "INIT")
    r1, r2 = block(m, "AUDIO", ["audio_output_method=server"])
    ok(r1[-1].startswith("2") and r2[-1].startswith("2"), "AUDIO server")
    r1, r2 = block(m, "LOGLEVEL", ["log_level=3"])
    ok(r2[-1].startswith("2"), "LOGLEVEL")

    m.send("LIST VOICES\n")
    r = m.reply()
    ok(len(r) == 9 and r[0].split("\t")[0][4:] == "ambar" and "ambar-en\ten" in r[4] and r[-1][3] == " ", "LIST VOICES")

    settings = ["pitch=0", "pitch_range=0", "rate=0", "volume=100", "punctuation_mode=some",
                "spelling_mode=off", "cap_let_recogn=none", "voice=male1",
                "language=pt", "synthesis_voice=NULL"]
    block(m, "SET", settings)
    m.send("SPEAK\n")
    ok(m.reply()[-1].startswith("202"), "SPEAK 202")
    ssml = ('<speak>Olá, <mark name="__spd_id_0"/>mundo &amp; companhia.'
            '<mark name="__spd_id_1"/>\n..ponto no começo.</speak>')
    m.send(ssml + "\n.\n")
    ok(m.reply()[-1].startswith("200"), "SPEAK 200")
    evs = m.until_end()
    kinds = [e[0] for e in evs]
    marks = [e[1] for e in evs if e[0] == "mark"]
    ok(kinds[0] == "701" and kinds[-1] == "702", "BEGIN ... END")
    ok(marks == ["__spd_id_0", "__spd_id_1"], "marcas em ordem: %s" % marks)
    i0 = kinds.index("mark")
    ok("audio" in kinds[1:i0] and "audio" in kinds[i0 + 1:], "áudio antes e depois da 1a marca")
    tot = sum(e[1] for e in evs if e[0] == "audio")
    ok(tot > 22050, "áudio gerado (%d amostras)" % tot)

    # STOP no meio de um texto longo
    block(m, "SET", settings[:2] + ["rate=-50"] + settings[3:])
    m.send("SPEAK\n"); m.reply()
    m.send("<speak>" + "Este é um texto bem longo para testar a interrupção. " * 20 + "</speak>\n.\n")
    m.reply()
    e = m.event()
    while e[0] != "701":
        e = m.event()
    m.event()
    t = time.time()
    m.send("STOP\n")
    evs = m.until_end()
    dt = time.time() - t
    ok(evs[-1][0] == "703", "STOP -> 703 STOP")
    ok(dt < 0.5, "parou em %.0f ms" % (dt * 1000))

    for cmd, arg in (("CHAR", "a"), ("CHAR", "space"), ("KEY", "kp_enter")):
        block(m, "SET", settings)
        m.send(cmd + "\n"); m.reply()
        m.send(arg + "\n.\n")
        ok(m.reply()[-1].startswith("200"), cmd + " " + arg + " 200")
        evs = m.until_end()
        ok(evs[0][0] == "701" and evs[-1][0] == "702" and any(e[0] == "audio" for e in evs), cmd + " " + arg + " fala")

    block(m, "SET", settings)
    m.send("SOUND_ICON\n"); m.reply()
    m.send("message\n.\n"); m.reply()
    evs = m.until_end()
    ok(("icon", "message") in evs, "SOUND_ICON -> 706")

    # voz por nome e soletração
    block(m, "SET", settings[:5] + ["spelling_mode=on", "cap_let_recogn=none", "voice=male1",
                                    "language=pt", "synthesis_voice=jade"])
    m.send("SPEAK\n"); m.reply()
    m.send("<speak>abc</speak>\n.\n"); m.reply()
    evs = m.until_end()
    ok(evs[-1][0] == "702", "soletração com a Jade")

    m.send("STOP\n")
    m.send("QUIT\n")
    ok(m.reply()[-1] == "210 OK QUIT", "QUIT")
    ok(m.p.wait(timeout=3) == 0, "saiu com 0")
    print("TUDO OK" if not falhas else "%d falhas" % falhas)
    sys.exit(1 if falhas else 0)


if __name__ == "__main__":
    main()
