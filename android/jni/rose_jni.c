/*
 * Ponte JNI entre o serviÃ§o de TTS do Android (RoseEngine.java) e o nÃºcleo.
 * Um objeto nativo por motor; a sÃ­ntese roda na thread de sÃ­ntese do
 * Android e devolve Ã¡udio em blocos por RoseEngine.onAudio(int bytes).
 */
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include "rose.h"

typedef struct {
    JNIEnv *env;
    jobject self;
    jmethodID on_audio;
    jbyteArray buf;
    jsize cap;          /* bytes */
} synth_ctx;

static int audio_cb(void *user, const short *pcm, size_t ns)
{
    synth_ctx *x = user;
    while (ns > 0) {
        size_t take = ns;
        if (take * 2 > (size_t)x->cap) take = (size_t)x->cap / 2;
        jbyte tmp[8192];
        size_t nb = take * 2;
        if (nb > sizeof tmp) { take = sizeof tmp / 2; nb = take * 2; }
        for (size_t i = 0; i < take; i++) {          /* PCM 16 bits little-endian */
            unsigned short v = (unsigned short)pcm[i];
            tmp[2 * i] = (jbyte)(v & 0xFF);
            tmp[2 * i + 1] = (jbyte)(v >> 8);
        }
        (*x->env)->SetByteArrayRegion(x->env, x->buf, 0, (jsize)nb, tmp);
        jboolean stop = (*x->env)->CallBooleanMethod(x->env, x->self, x->on_audio, (jint)nb);
        if ((*x->env)->ExceptionCheck(x->env)) return 1;
        if (stop) return 1;
        pcm += take;
        ns -= take;
    }
    return 0;
}

static rose *H(jlong h) { return (rose *)(intptr_t)h; }

JNIEXPORT jlong JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeNew(JNIEnv *env, jclass cls, jstring dir)
{
    const char *d = (*env)->GetStringUTFChars(env, dir, NULL);
    char err[256] = "";
    rose *r = rose_new(d, err, sizeof err);
    (*env)->ReleaseStringUTFChars(env, dir, d);
    if (!r) {
        jclass ex = (*env)->FindClass(env, "java/io/IOException");
        if (ex) (*env)->ThrowNew(env, ex, err[0] ? err : "rose_new falhou");
        return 0;
    }
    return (jlong)(intptr_t)r;
}

JNIEXPORT void JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeFree(JNIEnv *env, jclass cls, jlong h)
{
    if (h) rose_free(H(h));
}

JNIEXPORT jboolean JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeSetVoice(JNIEnv *env, jclass cls, jlong h, jstring name)
{
    const char *n = (*env)->GetStringUTFChars(env, name, NULL);
    int ok = rose_set_voice(H(h), n);
    (*env)->ReleaseStringUTFChars(env, name, n);
    return ok == 0 ? JNI_TRUE : JNI_FALSE;
}

/* "pt" ou "en": true se o idioma existe nos dados */
JNIEXPORT jboolean JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeSetLanguage(JNIEnv *env, jclass cls, jlong h, jstring lang)
{
    const char *l = (*env)->GetStringUTFChars(env, lang, NULL);
    int ok = rose_set_language(H(h), l);
    (*env)->ReleaseStringUTFChars(env, lang, l);
    return ok == 0 ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeSetParams(JNIEnv *env, jclass cls, jlong h,
                                                     jint rate, jint pitch, jint infl, jint vol)
{
    rose_set_rate(H(h), rate);
    rose_set_pitch_scale(H(h), pitch);
    rose_set_inflection(H(h), infl);
    rose_set_volume(H(h), vol);
}

JNIEXPORT jint JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeSampleRate(JNIEnv *env, jclass cls, jlong h)
{
    return rose_sample_rate(H(h));
}

/* 0 = ok, 1 = interrompido, <0 = erro */
JNIEXPORT jint JNICALL
Java_io_github_gogabs_rose_RoseEngine_nativeSynth(JNIEnv *env, jobject self, jlong h,
                                                 jstring text, jbyteArray buf)
{
    synth_ctx x;
    x.env = env;
    x.self = self;
    x.buf = buf;
    x.cap = (*env)->GetArrayLength(env, buf);
    jclass cls = (*env)->GetObjectClass(env, self);
    x.on_audio = (*env)->GetMethodID(env, cls, "onAudio", "(I)Z");
    if (!x.on_audio || x.cap < 2) return -1;
    const char *t = (*env)->GetStringUTFChars(env, text, NULL);
    /* GetStringUTFChars dÃ¡ "UTF-8 modificado": caracteres fora do BMP (emoji)
       vÃªm como pares substitutos de 3 bytes cada. Convertemos para UTF-8 real. */
    size_t n = strlen(t);
    char *u = malloc(n + 1);
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        unsigned char a = (unsigned char)t[i];
        if (a == 0xED && i + 5 < n && ((unsigned char)t[i + 1] & 0xF0) == 0xA0 &&
            (unsigned char)t[i + 3] == 0xED && ((unsigned char)t[i + 4] & 0xF0) == 0xB0) {
            unsigned hi = 0xD000 | (((unsigned char)t[i + 1] & 0x3F) << 6) | ((unsigned char)t[i + 2] & 0x3F);
            unsigned lo = 0xD000 | (((unsigned char)t[i + 4] & 0x3F) << 6) | ((unsigned char)t[i + 5] & 0x3F);
            unsigned cp = 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00);
            u[o++] = (char)(0xF0 | (cp >> 18));
            u[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
            u[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            u[o++] = (char)(0x80 | (cp & 0x3F));
            i += 6;
        } else {
            u[o++] = (char)a;
            i++;
        }
    }
    u[o] = 0;
    (*env)->ReleaseStringUTFChars(env, text, t);
    int r = rose_synth(H(h), u, audio_cb, &x);
    free(u);
    return r;
}
