/*
 * sd_rose: módulo de saída do Speech Dispatcher para o Rose.
 *
 * Fala o protocolo de módulos do Speech Dispatcher pela entrada e saída
 * padrão, sem depender da libspeechd. O áudio vai para o servidor tocar
 * (audio_output_method=server), em blocos "705", com as marcas de índice
 * intercaladas na posição certa. Uma thread sintetiza; a principal lê os
 * comandos, então STOP interrompe na hora.
 *
 *   AddModule "rose" "sd_rose" "rose.conf"
 *
 * rose.conf (opcional):
 *   RoseDataDir "/usr/share/rose/pt-BR"
 *   RoseDefaultVoice "ambar"
 */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rose.h"

#ifndef ROSE_DATADIR
#define ROSE_DATADIR "/usr/share/rose/pt-BR"
#endif

static const char *VOICES[] = { "ambar", "jade", "onix", "quartzo" };
#define NVOICES 4

typedef struct {
    int rate, pitch, pitch_range, volume;   /* -100..100 */
    int punct;                              /* ROSE_PUNCT_* */
    int spell;
    char voice[32];                         /* nome da voz do Rose */
    char lang[8];                           /* "pt" ou "en" (SET language=...) */
} settings;

typedef struct {
    int kind;        /* 0 = texto SSML, 1 = caractere, 2 = tecla, 3 = ícone */
    char *data;
    settings st;
} job;

static pthread_mutex_t out_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t job_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t job_cv = PTHREAD_COND_INITIALIZER;
static job *pending;              /* próximo trabalho (protegido por job_mx) */
static int busy;                  /* a thread está falando */
static volatile int stop_req;     /* 1 = STOP, 2 = PAUSE */
static int quitting;
static rose *R;
static char default_voice[32] = "ambar";
static settings cur = { 0, 0, 0, 100, ROSE_PUNCT_SOME, 0, "", "" };

/* ------------------------------------------------------------ saída */

static void out_lines(const char *s)
{
    pthread_mutex_lock(&out_mx);
    fputs(s, stdout);
    fflush(stdout);
    pthread_mutex_unlock(&out_mx);
}

static void reply(const char *s) { out_lines(s); }

static void ev_mark(const char *name)
{
    pthread_mutex_lock(&out_mx);
    printf("700-%s\n700 INDEX MARK\n", name);
    fflush(stdout);
    pthread_mutex_unlock(&out_mx);
}

/* bloco de áudio para o servidor: LF e '}' viram '}' + (byte ^ 0x20) */
static void send_audio(const short *pcm, size_t n, int rate)
{
    const unsigned char *b = (const unsigned char *)pcm;
    size_t nb = n * 2;
    pthread_mutex_lock(&out_mx);
    printf("705-bits=16\n705-num_channels=1\n705-sample_rate=%d\n705-num_samples=%zu\n705-big_endian=0\n705-AUDIO",
           rate, n);
    putchar('\0');
    for (size_t i = 0; i < nb; i++) {
        unsigned char c = b[i];
        if (c == '\n' || c == '}') { putchar('}'); putchar(c ^ 0x20); }
        else putchar(c);
    }
    fputs("\n705 AUDIO\n", stdout);
    fflush(stdout);
    pthread_mutex_unlock(&out_mx);
}

/* ------------------------------------------------------------ síntese */

typedef struct { int rate, began; } synth_ctx;

static int on_audio(void *user, const short *pcm, size_t n)
{
    synth_ctx *c = user;
    if (stop_req) return 1;
    if (!c->began) { out_lines("701 BEGIN\n"); c->began = 1; }
    send_audio(pcm, n, c->rate);
    return stop_req ? 1 : 0;
}

static void speak_text(synth_ctx *c, const char *txt)
{
    const char *p = txt;
    while (*p && isspace((unsigned char)*p)) p++;
    if (!*p || stop_req) return;
    rose_synth(R, txt, on_audio, c);
}

/* decodifica as entidades XML no lugar */
static void unescape(char *s)
{
    static const struct { const char *e; char c; } E[] = {
        { "&lt;", '<' }, { "&gt;", '>' }, { "&amp;", '&' }, { "&quot;", '"' }, { "&apos;", '\'' } };
    char *w = s;
    for (char *r = s; *r;) {
        int done = 0;
        if (*r == '&')
            for (size_t k = 0; k < sizeof E / sizeof *E; k++) {
                size_t l = strlen(E[k].e);
                if (!strncmp(r, E[k].e, l)) { *w++ = E[k].c; r += l; done = 1; break; }
            }
        if (!done) *w++ = *r++;
    }
    *w = 0;
}

/* soletração: cada caractere UTF-8 separado por espaço */
static char *spell_out(const char *s)
{
    size_t n = strlen(s);
    char *o = malloc(n * 2 + 1), *w = o;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        int l = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : 4;
        if (!isspace(*p)) {
            for (int k = 0; k < l && p[k]; k++) *w++ = (char)p[k];
            *w++ = ' ';
        }
        for (int k = 0; k < l && *p; k++) p++;
    }
    *w = 0;
    return o;
}

/* SSML: fala o texto entre as marcas e avisa cada <mark name="..."/> depois
   do áudio que vem antes dela; outras tags são ignoradas */
static void speak_ssml(synth_ctx *c, char *s, int spell)
{
    char *seg = s, *p = s;
    while (*p && !stop_req) {
        if (*p != '<') { p++; continue; }
        char *end = strchr(p, '>');
        if (!end) break;
        *p = 0;
        unescape(seg);
        if (spell) { char *sp = spell_out(seg); speak_text(c, sp); free(sp); }
        else speak_text(c, seg);
        *end = 0;
        if (!strncmp(p + 1, "mark", 4) && !stop_req) {
            char *nm = strstr(p + 1, "name=");
            if (nm) {
                char q = nm[5], *a = nm + 6, *b = strchr(a, q);
                if ((q == '"' || q == '\'') && b) {
                    *b = 0;
                    if (!c->began) { out_lines("701 BEGIN\n"); c->began = 1; }
                    ev_mark(a);
                }
            }
        }
        seg = p = end + 1;
    }
    if (!stop_req) {
        unescape(seg);
        if (spell) { char *sp = spell_out(seg); speak_text(c, sp); free(sp); }
        else speak_text(c, seg);
    }
}

static void apply(const settings *st)
{
    rose_set_voice(R, st->voice[0] ? st->voice : default_voice);
    if (rose_set_language(R, st->lang[0] ? st->lang : "pt") < 0) rose_set_language(R, "pt");
    /* velocidade: -100 = 50%, 0 = 100%, +100 = 600% (como no NVDA) */
    int rp = st->rate <= 0 ? 100 + st->rate / 2 : (int)(100 * pow(6.0, st->rate / 100.0) + 0.5);
    rose_set_rate(R, rp);
    rose_set_pitch_scale(R, (int)(100 * pow(2.0, st->pitch / 100.0) + 0.5));   /* meia a dobro */
    rose_set_inflection(R, 100 + st->pitch_range);
    rose_set_volume(R, (st->volume + 100) / 2);
    rose_set_punct_level(R, st->punct);
}

static void key_name(char *s)
{
    /* "kp_enter", "control_l" -> "kp enter", "control l" */
    for (char *p = s; *p; p++) if (*p == '_') *p = ' ';
}

static void *worker(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&job_mx);
        while (!pending && !quitting) pthread_cond_wait(&job_cv, &job_mx);
        if (quitting) { pthread_mutex_unlock(&job_mx); break; }
        job *j = pending;
        pending = NULL;
        busy = 1;
        pthread_mutex_unlock(&job_mx);

        synth_ctx c = { rose_sample_rate(R), 0 };
        apply(&j->st);
        if (j->kind == 3) {
            out_lines("701 BEGIN\n");
            c.began = 1;
            pthread_mutex_lock(&out_mx);
            printf("706-%s\n706 ICON\n", j->data);
            fflush(stdout);
            pthread_mutex_unlock(&out_mx);
        } else if (j->kind == 1) {
            if (!strcmp(j->data, "space")) speak_text(&c, "espaço");
            else speak_text(&c, j->data);
        } else if (j->kind == 2) {
            key_name(j->data);
            speak_text(&c, j->data);
        } else {
            speak_ssml(&c, j->data, j->st.spell);
        }
        if (!c.began) out_lines("701 BEGIN\n");
        if (stop_req == 2) out_lines("704 PAUSE\n");
        else if (stop_req) out_lines("703 STOP\n");
        else out_lines("702 END\n");
        free(j->data);
        free(j);

        pthread_mutex_lock(&job_mx);
        busy = 0;
        pthread_cond_broadcast(&job_cv);
        pthread_mutex_unlock(&job_mx);
    }
    return NULL;
}

/* interrompe a fala atual e espera a thread ficar livre */
static void halt(int how)
{
    pthread_mutex_lock(&job_mx);
    if (pending) { free(pending->data); free(pending); pending = NULL; }
    if (busy) {
        stop_req = how;
        while (busy) pthread_cond_wait(&job_cv, &job_mx);
    }
    stop_req = 0;
    pthread_mutex_unlock(&job_mx);
}

static void submit(int kind, char *data)
{
    halt(1);
    job *j = calloc(1, sizeof *j);
    j->kind = kind;
    j->data = data;
    j->st = cur;
    pthread_mutex_lock(&job_mx);
    pending = j;
    pthread_cond_signal(&job_cv);
    pthread_mutex_unlock(&job_mx);
}

/* ------------------------------------------------------------ protocolo */

static char *read_line(void)
{
    static char *buf;
    static size_t cap;
    ssize_t n = getline(&buf, &cap, stdin);
    if (n < 0) return NULL;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    return buf;
}

/* lê um bloco terminado por "." (desfaz o ponto duplicado) */
static char *read_block(void)
{
    size_t len = 0, cap = 256;
    char *o = malloc(cap);
    o[0] = 0;
    int first = 1;
    for (;;) {
        char *l = read_line();
        if (!l) { free(o); return NULL; }
        if (!strcmp(l, ".")) break;
        if (l[0] == '.' && l[1] == '.') l++;
        size_t n = strlen(l);
        if (len + n + 2 > cap) { while (len + n + 2 > cap) cap *= 2; o = realloc(o, cap); }
        if (!first) o[len++] = '\n';
        memcpy(o + len, l, n);
        len += n;
        o[len] = 0;
        first = 0;
    }
    return o;
}

static int voice_ok(const char *v)
{
    for (int i = 0; i < NVOICES; i++) if (!strcmp(v, VOICES[i])) return 1;
    return 0;
}

static void set_param(char *line)
{
    char *eq = strchr(line, '=');
    if (!eq) return;
    *eq = 0;
    const char *k = line, *v = eq + 1;
    int iv = atoi(v);
    if (iv < -100) iv = -100;
    if (iv > 100) iv = 100;
    if (!strcmp(k, "rate")) cur.rate = iv;
    else if (!strcmp(k, "pitch")) cur.pitch = iv;
    else if (!strcmp(k, "pitch_range")) cur.pitch_range = iv;
    else if (!strcmp(k, "volume")) cur.volume = iv;
    else if (!strcmp(k, "punctuation_mode")) {
        cur.punct = !strcmp(v, "none") ? ROSE_PUNCT_NONE : !strcmp(v, "all") ? ROSE_PUNCT_ALL :
                    !strcmp(v, "most") ? ROSE_PUNCT_MOST : ROSE_PUNCT_SOME;
    } else if (!strcmp(k, "spelling_mode")) cur.spell = !strcmp(v, "on");
    else if (!strcmp(k, "language")) {
        /* en, en-US, en_GB... -> inglês; o resto, português */
        snprintf(cur.lang, sizeof cur.lang, "%s", (v[0] == 'e' || v[0] == 'E') && (v[1] == 'n' || v[1] == 'N') ? "en" : "pt");
    } else if (!strcmp(k, "synthesis_voice")) {
        char b[32];
        snprintf(b, sizeof b, "%s", v);
        size_t bl = strlen(b);
        /* "ambar-en": a voz em inglês */
        if (bl > 3 && !strcmp(b + bl - 3, "-en")) { b[bl - 3] = 0; snprintf(cur.lang, sizeof cur.lang, "en"); }
        if (voice_ok(b)) snprintf(cur.voice, sizeof cur.voice, "%s", b);
    } else if (!strcmp(k, "voice")) {
        /* tipos de voz do SSIP: masculinas e femininas */
        const char *m = NULL;
        if (!strcmp(v, "male1")) m = "ambar";
        else if (!strcmp(v, "male2")) m = "onix";
        else if (!strcmp(v, "male3")) m = "quartzo";
        else if (!strncmp(v, "female", 6) || !strncmp(v, "child", 5)) m = "jade";
        if (m) snprintf(cur.voice, sizeof cur.voice, "%s", m);
    }
}

static void read_conf(const char *path, char *datadir, size_t cap)
{
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char key[64], val[400];
        if (sscanf(line, " %63s \"%399[^\"]\"", key, val) != 2 &&
            sscanf(line, " %63s %399s", key, val) != 2) continue;
        if (key[0] == '#') continue;
        if (!strcmp(key, "RoseDataDir")) snprintf(datadir, cap, "%s", val);
        else if (!strcmp(key, "RoseDefaultVoice") && voice_ok(val)) snprintf(default_voice, sizeof default_voice, "%s", val);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    char datadir[400] = ROSE_DATADIR, err[256] = "";
    const char *env = getenv("ROSE_DATA");
    if (env && *env) snprintf(datadir, sizeof datadir, "%s", env);
    read_conf(argc > 1 ? argv[1] : NULL, datadir, sizeof datadir);

    char *l = read_line();
    if (!l || strcmp(l, "INIT")) return 3;
    R = rose_new(datadir, err, sizeof err);
    if (!R) {
        printf("399-Rose: %s (%s)\n399 ERR CANT INIT MODULE\n", err, datadir);
        fflush(stdout);
        return 1;
    }
    snprintf(cur.voice, sizeof cur.voice, "%s", default_voice);
    pthread_t th;
    pthread_create(&th, NULL, worker, NULL);
    reply("299-Rose iniciado\n299 OK LOADED SUCCESSFULLY\n");

    while ((l = read_line())) {
        if (!strcmp(l, "SET")) {
            reply("203 OK RECEIVING SETTINGS\n");
            for (;;) {
                char *s = read_line();
                if (!s || !strcmp(s, ".")) break;
                set_param(s);
            }
            reply("203 OK SETTINGS RECEIVED\n");
        } else if (!strcmp(l, "AUDIO")) {
            reply("207 OK RECEIVING AUDIO SETTINGS\n");
            int server = 0;
            for (;;) {
                char *s = read_line();
                if (!s || !strcmp(s, ".")) break;
                if (!strcmp(s, "audio_output_method=server")) server = 1;
            }
            if (server) reply("203 OK AUDIO INITIALIZED\n");
            else reply("300 ERR ONLY SERVER AUDIO SUPPORTED\n");
        } else if (!strcmp(l, "LOGLEVEL")) {
            reply("207 OK RECEIVING LOGLEVEL SETTINGS\n");
            for (;;) { char *s = read_line(); if (!s || !strcmp(s, ".")) break; }
            reply("203 OK LOGLEVEL SET\n");
        } else if (!strcmp(l, "SPEAK") || !strcmp(l, "CHAR") || !strcmp(l, "KEY") || !strcmp(l, "SOUND_ICON")) {
            int kind = l[1] == 'P' ? 0 : l[0] == 'C' ? 1 : l[0] == 'K' ? 2 : 3;
            reply("202 OK RECEIVING MESSAGE\n");
            char *d = read_block();
            if (!d) break;
            reply("200 OK SPEAKING\n");
            submit(kind, d);
        } else if (!strcmp(l, "STOP")) {
            halt(1);
        } else if (!strcmp(l, "PAUSE")) {
            halt(2);
        } else if (!strncmp(l, "LIST VOICES", 11)) {
            pthread_mutex_lock(&out_mx);
            for (int i = 0; i < NVOICES; i++) printf("200-%s\tpt\tnone\n", VOICES[i]);
            if (rose_has_language(R, "en"))
                for (int i = 0; i < NVOICES; i++) printf("200-%s-en\ten\tnone\n", VOICES[i]);
            printf("200 OK VOICE LIST SENT\n");
            fflush(stdout);
            pthread_mutex_unlock(&out_mx);
        } else if (!strncmp(l, "DEBUG", 5)) {
            reply("200 OK DEBUGGING\n");
        } else if (!strcmp(l, "QUIT")) {
            halt(1);
            reply("210 OK QUIT\n");
            break;
        } else {
            reply("300 ERR UNKNOWN COMMAND\n");
        }
    }
    halt(1);
    pthread_mutex_lock(&job_mx);
    quitting = 1;
    pthread_cond_broadcast(&job_cv);
    pthread_mutex_unlock(&job_mx);
    pthread_join(th, NULL);
    rose_free(R);
    return 0;
}
