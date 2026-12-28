# Driver do NVDA para o sintetizador Rose (Really Open Speech Engine).
#
# A fala roda numa thread própria: cada pedaço de texto entre marcadores vira
# áudio na DLL, bloco a bloco, direto para o nvwave. Marcadores (IndexCommand)
# entram na fila de áudio como blocos vazios com onDone, então são avisados
# exatamente quando o áudio anterior termina de tocar. cancel() muda a
# "geração": a DLL para no próximo bloco e a fila é descartada.
#
# Idiomas: português e inglês. Cada voz existe nos dois ("ambar" e
# "ambar-en"); a voz escolhida dá o idioma principal, e o LangChangeCommand
# (troca automática de idioma do NVDA, quando o documento marca o idioma)
# muda para o outro no meio da fala.

import ctypes
import os
import queue
import struct
import threading
from ctypes import CFUNCTYPE, POINTER, c_char_p, c_int, c_short, c_size_t, c_void_p

import config
import nvwave
from logHandler import log
from speech.commands import (
	BreakCommand,
	CharacterModeCommand,
	IndexCommand,
	LangChangeCommand,
	PitchCommand,
	RateCommand,
	VolumeCommand,
)
from synthDriverHandler import SynthDriver as BaseSynthDriver
from synthDriverHandler import VoiceInfo, synthDoneSpeaking, synthIndexReached

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "data", "pt-BR")   # o inglês vem de data\en-US, ao lado
DLL = os.path.join(HERE, "rose.dll" if struct.calcsize("P") == 8 else "rose32.dll")

AUDIO_FN = CFUNCTYPE(c_int, c_void_p, POINTER(c_short), c_size_t)

VOICE_NAMES = {
	"ambar": "Âmbar",
	"jade": "Jade",
	"onix": "Ônix",
	"quartzo": "Quartzo",
}


def _load_dll():
	dll = ctypes.CDLL(DLL)
	dll.rose_new.restype = c_void_p
	dll.rose_new.argtypes = [c_char_p, c_char_p, c_size_t]
	dll.rose_free.argtypes = [c_void_p]
	dll.rose_set_voice.argtypes = [c_void_p, c_char_p]
	dll.rose_set_language.argtypes = [c_void_p, c_char_p]
	dll.rose_has_language.argtypes = [c_void_p, c_char_p]
	dll.rose_synth.argtypes = [c_void_p, c_char_p, AUDIO_FN, c_void_p]
	dll.rose_sample_rate.argtypes = [c_void_p]
	for n in ("rose_set_rate", "rose_set_pitch_scale", "rose_set_inflection", "rose_set_volume", "rose_set_punct_level"):
		getattr(dll, n).argtypes = [c_void_p, c_int]
	return dll


def _rate_percent(v):
	"""0..100 do NVDA -> % de velocidade: 0 = 50%, 50 = 100%, 100 = 600%."""
	v = max(0, min(100, v))
	if v <= 50:
		return int(round(50 * 2 ** (v / 50.0)))
	return int(round(100 * 6 ** ((v - 50) / 50.0)))


def _pitch_percent(v):
	"""0..100 -> % do tom do perfil (50 = como no perfil)."""
	return int(round(100 * 2 ** ((max(0, min(100, v)) - 50) / 60.0)))


def _inflection_percent(v):
	"""0..100 -> % da entonação do perfil. 80 (padrão do NVDA) = como no perfil."""
	v = max(0, min(100, v))
	return int(round(v * 1.25 if v <= 80 else 100 + (v - 80) * 5))


class SynthDriver(BaseSynthDriver):
	name = "rose"
	description = "Rose"

	supportedSettings = (
		BaseSynthDriver.VoiceSetting(),
		BaseSynthDriver.RateSetting(),
		BaseSynthDriver.RateBoostSetting(),
		BaseSynthDriver.PitchSetting(),
		BaseSynthDriver.InflectionSetting(),
		BaseSynthDriver.VolumeSetting(),
	)
	supportedCommands = {
		IndexCommand,
		CharacterModeCommand,
		LangChangeCommand,
		BreakCommand,
		PitchCommand,
		RateCommand,
		VolumeCommand,
	}
	supportedNotifications = {synthIndexReached, synthDoneSpeaking}

	@classmethod
	def check(cls):
		return os.path.isfile(DLL) and os.path.isdir(DATA)

	def __init__(self):
		super().__init__()
		self._dll = _load_dll()
		err = ctypes.create_string_buffer(512)
		self._h = self._dll.rose_new(DATA.encode("mbcs"), err, len(err))
		if not self._h:
			raise RuntimeError("rose: " + err.value.decode("utf-8", "replace"))
		# o NVDA já trata a pontuação conforme o nível escolhido nele: os
		# símbolos que sobram no texto são os que ele decidiu não falar
		self._dll.rose_set_punct_level(self._h, 0)
		self._rate = 50
		self._rateBoost = False
		self._pitch = 50
		self._inflection = 80
		self._volume = 100
		self._voice = "ambar"
		self._base = "pt"   # idioma da voz escolhida
		self._hasEn = bool(self._dll.rose_has_language(self._h, b"en"))
		self._gen = 0
		self._lock = threading.Lock()
		self._queue = queue.Queue()
		self._player = nvwave.WavePlayer(
			channels=1,
			samplesPerSec=self._dll.rose_sample_rate(self._h),
			bitsPerSample=16,
			outputDevice=config.conf["audio"]["outputDevice"],
		)
		self._thread = threading.Thread(target=self._run, name="rose", daemon=True)
		self._thread.start()

	def terminate(self):
		self.cancel()
		self._queue.put(None)
		self._thread.join(2)
		self._player.close()
		if self._h:
			self._dll.rose_free(self._h)
			self._h = None
		super().terminate()

	# --- fala ---------------------------------------------------------------

	def speak(self, speechSequence):
		jobs = []
		text = []
		# (deslocamento, multiplicador) sobre a escala 0..100 do NVDA; o tom
		# das maiúsculas, por exemplo, vem como deslocamento
		mods = {"rate": (0, 1.0), "pitch": (0, 1.0), "volume": (0, 1.0)}

		def flush():
			if text:
				# pedaços separados não podem grudar: com erro ortográfico o NVDA manda
				# "erro ortográfico" e a letra como textos separados (virava "ortográficoc")
				s = " ".join(text).strip()
				if s:
					jobs.append(("text", s, dict(mods)))
				text.clear()

		for item in speechSequence:
			if isinstance(item, str):
				text.append(item)
			elif isinstance(item, IndexCommand):
				flush()
				jobs.append(("index", item.index))
			elif isinstance(item, BreakCommand):
				flush()
				jobs.append(("break", item.time))
			elif isinstance(item, PitchCommand):
				flush()
				mods["pitch"] = (item.offset, item.multiplier)
			elif isinstance(item, RateCommand):
				flush()
				mods["rate"] = (item.offset, item.multiplier)
			elif isinstance(item, VolumeCommand):
				flush()
				mods["volume"] = (item.offset, item.multiplier)
			elif isinstance(item, CharacterModeCommand):
				# letras soltas já são lidas pelo nome; só separa os pedaços
				flush()
			elif isinstance(item, LangChangeCommand):
				flush()
				jobs.append(("lang", item.lang))
			else:
				log.debugWarning("rose: comando não suportado %r" % item)
		flush()
		jobs.append(("done",))
		with self._lock:
			gen = self._gen
		self._queue.put((gen, jobs))

	def cancel(self):
		with self._lock:
			self._gen += 1
		try:
			while True:
				self._queue.get_nowait()
		except queue.Empty:
			pass
		self._player.stop()

	def pause(self, switch):
		self._player.pause(switch)

	def _alive(self, gen):
		return gen == self._gen

	def _run(self):
		while True:
			job = self._queue.get()
			if job is None:
				return
			gen, items = job
			try:
				self._play(gen, items)
			except Exception:
				log.error("rose: erro na síntese", exc_info=True)

	def _apply(self, mods):
		def adj(value, key):
			off, mul = mods[key]
			return max(0, min(100, (value + off) * mul))
		rate = _rate_percent(adj(self._rate, "rate")) * (2 if self._rateBoost else 1)
		self._dll.rose_set_rate(self._h, int(min(600, rate)))
		self._dll.rose_set_pitch_scale(self._h, _pitch_percent(adj(self._pitch, "pitch")))
		self._dll.rose_set_inflection(self._h, _inflection_percent(self._inflection))
		self._dll.rose_set_volume(self._h, int(adj(self._volume, "volume")))

	def _play(self, gen, items):
		player = self._player

		def on_audio(user, pcm, n):
			if not self._alive(gen):
				return 1
			player.feed(ctypes.string_at(pcm, n * 2))
			return 0 if self._alive(gen) else 1

		cb = AUDIO_FN(on_audio)
		# índices ainda não avisados: com o player parado (só um som do NVDA na
		# frase, como no erro ortográfico) o bloco vazio não chama onDone, e o NVDA
		# fica esperando o índice para sempre
		pending = []
		plock = threading.Lock()

		def reached(idx):
			with plock:
				if idx not in pending:
					return
				pending.remove(idx)
			synthIndexReached.notify(synth=self, index=idx)

		self._dll.rose_set_language(self._h, self._base.encode("ascii"))
		for it in items:
			if not self._alive(gen):
				return
			kind = it[0]
			if kind == "lang":
				# None = volta ao idioma da voz; idioma que o Rose não tem também
				lang = (it[1] or "").lower()[:2]
				if lang not in ("pt", "en") or (lang == "en" and not self._hasEn):
					lang = self._base
				self._dll.rose_set_language(self._h, lang.encode("ascii"))
				continue
			if kind == "text":
				self._apply(it[2])
				self._dll.rose_synth(self._h, it[1].encode("utf-8"), cb, None)
			elif kind == "index":
				idx = it[1]
				with plock:
					pending.append(idx)
				player.feed(b"", 0, onDone=lambda idx=idx: reached(idx))
			elif kind == "break":
				n = int(self._dll.rose_sample_rate(self._h) * it[1] / 1000)
				if n > 0:
					player.feed(bytes(n * 2))
			elif kind == "done":
				player.idle()
				if self._alive(gen):
					for idx in list(pending):
						reached(idx)
					synthDoneSpeaking.notify(synth=self)

	# --- configurações ------------------------------------------------------

	def _get_rate(self):
		return self._rate

	def _set_rate(self, v):
		self._rate = v

	def _get_rateBoost(self):
		return self._rateBoost

	def _set_rateBoost(self, v):
		self._rateBoost = bool(v)

	def _get_pitch(self):
		return self._pitch

	def _set_pitch(self, v):
		self._pitch = v

	def _get_inflection(self):
		return self._inflection

	def _set_inflection(self, v):
		self._inflection = v

	def _get_volume(self):
		return self._volume

	def _set_volume(self, v):
		self._volume = v

	def _getAvailableVoices(self):
		voices = {}
		vdir = os.path.join(DATA, "voices")
		names = [f[:-4] for f in sorted(os.listdir(vdir)) if f.endswith(".txt")]
		for vid in names:
			voices[vid] = VoiceInfo(vid, VOICE_NAMES.get(vid, vid.capitalize()), "pt_BR")
		if self._hasEn:
			for vid in names:
				voices[vid + "-en"] = VoiceInfo(vid + "-en", VOICE_NAMES.get(vid, vid.capitalize()) + " (inglês)", "en_US")
		return voices

	def _get_voice(self):
		return self._voice

	def _set_voice(self, v):
		if v not in self.availableVoices:
			v = "ambar"
		base = v[:-3] if v.endswith("-en") else v
		self._base = "en" if v.endswith("-en") else "pt"
		self._dll.rose_set_voice(self._h, base.encode("ascii"))
		self._dll.rose_set_language(self._h, self._base.encode("ascii"))
		self._voice = v

	def _get_language(self):
		return "en_US" if self._base == "en" else "pt_BR"

	def _get_availableLanguages(self):
		return {"pt_BR", "en_US"} if self._hasEn else {"pt_BR"}
