"""Testa o driver do NVDA fora do NVDA, com módulos falsos.

uso: python nvda/test_driver.py build/addon/synthDrivers
O player falso "toca" em tempo real acelerado (x20) e chama onDone na ordem.
Confere: marcadores na ordem e depois do áudio anterior, fim de fala avisado,
cancelamento rápido, troca de voz e configurações.
"""
import sys, types, time, threading, collections

SPEED = 20.0
events = []
lock = threading.Lock()


def note(*a):
    with lock:
        events.append((time.perf_counter(),) + a)


# ---- módulos falsos do NVDA -------------------------------------------------
config = types.ModuleType("config")
config.conf = {"audio": {"outputDevice": "default"}}

nvwave = types.ModuleType("nvwave")


class WavePlayer:
    def __init__(self, channels, samplesPerSec, bitsPerSample, outputDevice, **kw):
        self.fs = samplesPerSec
        self.q = collections.deque()
        self.cv = threading.Condition()
        self.stopped = False
        self.played = 0
        threading.Thread(target=self._loop, daemon=True).start()

    def _loop(self):
        while True:
            with self.cv:
                while not self.q:
                    self.cv.wait()
                data, cb = self.q[0]
            time.sleep(len(data) / 2 / self.fs / SPEED)
            with self.cv:
                if self.q and self.q[0][0] is data:
                    self.q.popleft()
                    self.played += len(data) // 2
                    self.cv.notify_all()
                else:
                    continue
            if cb:
                cb()

    drop_empty = False  # imita o nvwave parado: bloco vazio é ignorado, sem onDone

    def feed(self, data, size=None, onDone=None):
        if self.drop_empty and not data and not self.q:
            return
        with self.cv:
            while len(self.q) > 8 and not self.stopped:
                self.cv.wait(0.05)
            self.q.append((bytes(data), onDone))
            self.cv.notify_all()

    def idle(self):
        with self.cv:
            while self.q:
                self.cv.wait(0.05)

    def stop(self):
        with self.cv:
            self.q.clear()
            self.cv.notify_all()
        note("stop")

    def pause(self, switch):
        note("pause", switch)

    def close(self):
        pass


nvwave.WavePlayer = WavePlayer

logHandler = types.ModuleType("logHandler")


class _Log:
    def __getattr__(self, n):
        return lambda *a, **k: print("LOG", n, a)


logHandler.log = _Log()

speech = types.ModuleType("speech")
commands = types.ModuleType("speech.commands")


class _Cmd:
    def __init__(self, *a, **k):
        self.a = a
        self.__dict__.update(k)


class IndexCommand(_Cmd):
    def __init__(self, index):
        self.index = index


class BreakCommand(_Cmd):
    def __init__(self, time):
        self.time = time


class _Pros(_Cmd):
    def __init__(self, offset=0, multiplier=1):
        self.offset, self.multiplier = offset, multiplier


class PitchCommand(_Pros): pass
class RateCommand(_Pros): pass
class VolumeCommand(_Pros): pass


class CharacterModeCommand(_Cmd):
    def __init__(self, state):
        self.state = state


class LangChangeCommand(_Cmd):
    def __init__(self, lang):
        self.lang = lang


for c in (IndexCommand, BreakCommand, PitchCommand, RateCommand, VolumeCommand, CharacterModeCommand, LangChangeCommand):
    setattr(commands, c.__name__, c)
speech.commands = commands

sdh = types.ModuleType("synthDriverHandler")


class _Action:
    def __init__(self, name):
        self.name = name

    def notify(self, **k):
        note(self.name, k.get("index"))


sdh.synthIndexReached = _Action("index")
sdh.synthDoneSpeaking = _Action("done")


class VoiceInfo:
    def __init__(self, id, displayName, language=None):
        self.id, self.displayName, self.language = id, displayName, language


class _Setting:
    def __init__(self, *a, **k):
        pass


class SynthDriver:
    VoiceSetting = RateSetting = RateBoostSetting = PitchSetting = InflectionSetting = VolumeSetting = classmethod(lambda cls, *a, **k: _Setting())

    def __init__(self):
        pass

    def terminate(self):
        pass

    @property
    def availableVoices(self):
        return self._getAvailableVoices()


sdh.SynthDriver = SynthDriver
sdh.VoiceInfo = VoiceInfo
for name, m in (("config", config), ("nvwave", nvwave), ("logHandler", logHandler), ("speech", speech),
                ("speech.commands", commands), ("synthDriverHandler", sdh)):
    sys.modules[name] = m

# ---- testes -----------------------------------------------------------------
sys.path.insert(0, sys.argv[1])
import rose  # noqa: E402

ok = True


def check(cond, msg):
    global ok
    print(("ok   " if cond else "FALHA") + " " + msg)
    ok &= bool(cond)


def wait_for(kind, timeout=10):
    t = time.time()
    while time.time() - t < timeout:
        with lock:
            if any(e[1] == kind for e in events):
                return True
        time.sleep(0.01)
    return False


assert rose.SynthDriver.check(), "check() falhou"
s = rose.SynthDriver()
check(set(s.availableVoices) >= {"ambar", "jade", "onix", "quartzo"}, "vozes: " + ", ".join(sorted(s.availableVoices)))

# 1. marcadores em ordem, depois do áudio, e fim de fala
events.clear()
t0 = time.perf_counter()
s.speak([IndexCommand(1), "Primeira frase do teste.", IndexCommand(2), "Segunda frase, um pouco maior que a primeira.",
         IndexCommand(3), BreakCommand(300), "Fim.", IndexCommand(4)])
check(wait_for("done"), "fim de fala avisado")
idx = [e[2] for e in events if e[1] == "index"]
check(idx == [1, 2, 3, 4], "marcadores na ordem: %s" % idx)
tidx = {e[2]: e[0] for e in events if e[1] == "index"}
tdone = [e[0] for e in events if e[1] == "done"][0]
check(tidx[2] - tidx[1] > 1.0 / SPEED and tidx[4] <= tdone, "marcadores esperam o áudio anterior tocar")

# 2. cancelamento no meio de um texto longo
events.clear()
s.speak(["Um texto bem comprido para ser interrompido no meio da leitura. " * 20, IndexCommand(9)])
time.sleep(0.15)
tc = time.perf_counter()
s.cancel()
time.sleep(0.5)
idx = [e[2] for e in events if e[1] == "index"]
check(9 not in idx and not any(e[1] == "done" for e in events), "cancelado: sem marcador nem fim depois do cancel")
played_after = s._player.played
time.sleep(0.3)
check(s._player.played == played_after, "nada mais toca depois do cancel")

# 3. fala logo depois do cancel funciona
events.clear()
s.speak(["Depois do cancelamento.", IndexCommand(5)])
check(wait_for("done"), "fala depois do cancel")
check([e[2] for e in events if e[1] == "index"] == [5], "marcador depois do cancel")

# 4. configurações e vozes; maiúscula com tom mais alto; modo caractere
for v in ("jade", "onix", "quartzo", "ambar"):
    s.voice = v if False else v
    s._set_voice(v)
for r in (0, 50, 100):
    s._set_rate(r)
    events.clear()
    s.speak([CharacterModeCommand(True), PitchCommand(multiplier=1.3), "B", PitchCommand(), "c",
             CharacterModeCommand(False), " Texto normal.", IndexCommand(7)])
    check(wait_for("done"), "velocidade %d: fala completa" % r)
s._set_rateBoost(True)
s._set_rate(100)
events.clear()
s.speak(["Velocidade máxima com o reforço.", IndexCommand(8)])
check(wait_for("done"), "reforço de velocidade")
s._set_rateBoost(False)
s._set_pitch(0); s._set_inflection(0); s._set_volume(0)
events.clear(); s.speak(["Tom mínimo.", IndexCommand(1)]); check(wait_for("done"), "tom/entonação/volume mínimos")
s._set_pitch(100); s._set_inflection(100); s._set_volume(100)
events.clear(); s.speak(["Tom máximo.", IndexCommand(1)]); check(wait_for("done"), "tom/entonação/volume máximos")
events.clear(); s.speak(["", "   ", IndexCommand(3)]); check(wait_for("done"), "texto vazio só com marcador")
check([e[2] for e in events if e[1] == "index"] == [3], "marcador de texto vazio")

# 4b. frase só com marcador e o player parado (som de erro ortográfico do NVDA)
WavePlayer.drop_empty = True
events.clear(); s.speak([IndexCommand(19)]); check(wait_for("done"), "só marcador, player parado")
check([e[2] for e in events if e[1] == "index"] == [19], "marcador avisado mesmo sem áudio")
events.clear(); s.speak([CharacterModeCommand(True), "b", IndexCommand(20)]); check(wait_for("done"), "letra depois do som")
WavePlayer.drop_empty = False

# 4c. inglês: vozes em inglês e troca de idioma no meio da fala
check({"ambar-en", "jade-en", "onix-en", "quartzo-en"} <= set(s.availableVoices), "vozes em inglês")
s._set_voice("jade-en")
check(s._get_language() == "en_US", "voz em inglês muda o idioma")
events.clear(); s.speak(["Hello, this is English.", IndexCommand(1)]); check(wait_for("done"), "fala em inglês")
s._set_voice("ambar")
check(s._get_language() == "pt_BR", "voz em português volta o idioma")
events.clear()
s.speak(["Em português,", LangChangeCommand("en_US"), "and now in English,", LangChangeCommand(None), "e de volta.",
         LangChangeCommand("fr_FR"), "Bonjour.", IndexCommand(2)])
check(wait_for("done"), "troca de idioma no meio da fala")
check([e[2] for e in events if e[1] == "index"] == [2], "marcador depois das trocas")

# 5. muitos cancelamentos seguidos (digitação rápida)
for i in range(50):
    s.speak(["letra %d" % i])
    s.cancel()
events.clear()
s.speak(["Ainda vivo.", IndexCommand(1)])
check(wait_for("done"), "50 cancelamentos seguidos")

s.terminate()
print("TUDO OK" if ok else "HOUVE FALHAS")
sys.exit(0 if ok else 1)
