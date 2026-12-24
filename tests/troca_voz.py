# Trocar de voz e voltar não pode deixar resto da voz anterior (eq, pulso)
import ctypes, os, sys
d = ctypes.CDLL(os.path.abspath("build/rose.dll"))
d.rose_new.restype = ctypes.c_void_p; d.rose_new.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t]
d.rose_set_voice.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
CB = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_short), ctypes.c_size_t)
def say(r):
    out = []
    def cb(u, b, n):
        out.extend(b[:n]); return 0
    f = CB(cb); d.rose_synth.argtypes = [ctypes.c_void_p, ctypes.c_char_p, CB, ctypes.c_void_p]
    d.rose_synth(r, "A casa é bela, e a porta é nova.".encode(), f, None)
    return out
r = d.rose_new(os.path.abspath("data/pt-BR").encode(), ctypes.create_string_buffer(256), 256)
d.rose_set_voice(r, b"quartzo"); a = say(r)
d.rose_set_voice(r, b"quartzo_pulso"); b = say(r)
d.rose_set_voice(r, b"quartzo"); c = say(r)
ok = a == c and a != b
print("troca de voz:", "OK" if ok else "FALHOU"); sys.exit(0 if ok else 1)

