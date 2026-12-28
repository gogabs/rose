/*
 * rose: texto -> .pho (MBROLA) ou lista de fonemas.
 *
 *   rose [opções] [texto...]
 *     -d PASTA   dados do idioma (padrão: data/pt-BR)
 *     -f ARQ     lê o texto de um arquivo UTF-8 (padrão: argumentos ou stdin)
 *     -o ARQ     grava a saída em arquivo
 *     -r PCT     velocidade em % (100 = normal)
 *     -p HZ      tom de base (padrão 110)
 *     -l NÍVEL   pontuação: none, some, most, all (padrão some)
 *     -m ARQ     mapa de fonemas para a voz MBROLA
 *     -x         mostra fonemas por palavra em vez de .pho
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rose.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <io.h>
#include <fcntl.h>
#endif

static void write_file(void *user, const char *s, size_t n) { fwrite(s, 1, n, (FILE *)user); }

static char *read_all(FILE *f)
{
    size_t cap = 4096, n = 0;
    char *b = malloc(cap);
    size_t k;
    while ((k = fread(b + n, 1, cap - n - 1, f)) > 0) {
        n += k;
        if (cap - n < 2) { cap *= 2; b = realloc(b, cap); }
    }
    b[n] = 0;
    return b;
}

static int file_exists(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (f) { fclose(f); return 1; }
    return 0;
}

static void exe_dir(char *out, size_t cap, const char *argv0)
{
    out[0] = 0;
#ifdef _WIN32
    GetModuleFileNameA(NULL, out, (DWORD)cap);
    (void)argv0;
#else
    ssize_t r = -1;
    (void)r;
    snprintf(out, cap, "%s", argv0);
#endif
    char *s1 = strrchr(out, '/'), *s2 = strrchr(out, '\\');
    char *s = s1 > s2 ? s1 : s2;
    if (s) *s = 0; else snprintf(out, cap, ".");
}

static const char *find_data(const char *argv0)
{
    static char buf[1024];
    char ed[900], test[1100];
    const char *env = getenv("ROSE_DATA");
    if (env) return env;
    if (file_exists("data/pt-BR/phonemes.txt")) return "data/pt-BR";
    exe_dir(ed, sizeof ed, argv0);
    const char *rel[] = { "/data/pt-BR", "/../data/pt-BR" };
    for (int i = 0; i < 2; i++) {
        snprintf(test, sizeof test, "%s%s/phonemes.txt", ed, rel[i]);
        if (file_exists(test)) { snprintf(buf, sizeof buf, "%s%s", ed, rel[i]); return buf; }
    }
    return "data/pt-BR";
}

typedef struct { short *v; size_t n, cap; } pcmbuf;

static int collect(void *user, const short *pcm, size_t n)
{
    pcmbuf *b = user;
    if (b->n + n > b->cap) {
        while (b->n + n > b->cap) b->cap = b->cap ? b->cap * 2 : 65536;
        b->v = realloc(b->v, b->cap * sizeof *b->v);
    }
    memcpy(b->v + b->n, pcm, n * sizeof *pcm);
    b->n += n;
    return 0;
}

static void put32(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; }

static unsigned char *make_wav(const short *pcm, size_t n, int fs, size_t *len)
{
    size_t data = n * 2;
    unsigned char *w = malloc(44 + data);
    memcpy(w, "RIFF", 4); put32(w + 4, (unsigned)(36 + data));
    memcpy(w + 8, "WAVEfmt ", 8); put32(w + 16, 16);
    put16(w + 20, 1); put16(w + 22, 1);
    put32(w + 24, (unsigned)fs); put32(w + 28, (unsigned)fs * 2);
    put16(w + 32, 2); put16(w + 34, 16);
    memcpy(w + 36, "data", 4); put32(w + 40, (unsigned)data);
    for (size_t i = 0; i < n; i++) put16(w + 44 + 2 * i, (unsigned short)pcm[i]);
    *len = 44 + data;
    return w;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    /* argumentos em UTF-8 no Windows */
    int wargc;
    LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    char **uargv = malloc(sizeof(char *) * (size_t)(wargc + 1));
    for (int i = 0; i < wargc; i++) {
        int need = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, NULL, 0, NULL, NULL);
        uargv[i] = malloc((size_t)need);
        WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, uargv[i], need, NULL, NULL);
    }
    uargv[wargc] = NULL;
    argc = wargc;
    argv = uargv;
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
#endif

    const char *datadir = NULL, *infile = NULL, *outfile = NULL, *mapfile = NULL;
    const char *wavfile = NULL;
    const char *voice = NULL, *lang = NULL;
    int rate = 100, pitch = 0, level = ROSE_PUNCT_SOME, phon = 0, play = 0, volume = 100;
    int i = 1;
    for (; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] != '-' || !a[1]) break;
        if (!strcmp(a, "--")) { i++; break; }
        const char *v = (i + 1 < argc) ? argv[i + 1] : NULL;
        switch (a[1]) {
        case 'd': datadir = v; i++; break;
        case 'f': infile = v; i++; break;
        case 'o': outfile = v; i++; break;
        case 'm': mapfile = v; i++; break;
        case 'r': rate = v ? atoi(v) : 100; i++; break;
        case 'p': pitch = v ? atoi(v) : 0; i++; break;
        case 'V': voice = v; i++; break;
        case 'L': lang = v; i++; break;
        case 'l':
            if (!v) break;
            level = !strcmp(v, "none") ? 0 : !strcmp(v, "some") ? 1 : !strcmp(v, "most") ? 2 : 3;
            i++;
            break;
        case 'x': phon = 1; break;
        case 'w': wavfile = v; i++; break;
        case 'a': play = 1; break;
        case 'v': volume = v ? atoi(v) : 100; i++; break;
        case 'h':
        default:
            fprintf(stderr,
                "uso: rose [-a] [-w saida.wav] [-V voz] [-L pt|en] [-d dados] [-f entrada] [-o saida.pho]\n"
                "          [-r velocidade%%] [-p hz] [-v volume%%] [-l none|some|most|all]\n"
                "          [-m mapa] [-x] [texto...]\n"
                "  -a  fala o texto    -w  grava WAV    sem -a/-w: gera .pho (MBROLA)\n"
                "  -V  voz: ambar (padrão), jade, onix ou quartzo\n"
                "  -x  mostra fonemas por palavra\n");
            return a[1] == 'h' ? 0 : 2;
        }
    }

    char *text;
    if (i < argc) {
        size_t len = 0;
        for (int k = i; k < argc; k++) len += strlen(argv[k]) + 1;
        text = malloc(len + 1);
        text[0] = 0;
        for (int k = i; k < argc; k++) { strcat(text, argv[k]); if (k + 1 < argc) strcat(text, " "); }
    } else if (infile) {
        FILE *f = fopen(infile, "rb");
        if (!f) { fprintf(stderr, "não abri %s\n", infile); return 1; }
        text = read_all(f);
        fclose(f);
    } else {
        text = read_all(stdin);
    }
    /* pula BOM */
    char *t = text;
    if ((unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF) t += 3;

    char err[256];
    rose *f = rose_new(datadir ? datadir : find_data(argv[0]), err, sizeof err);
    if (!f) { fprintf(stderr, "erro: %s\n", err); return 1; }
    if (lang && rose_set_language(f, lang) < 0) {
        fprintf(stderr, "idioma indisponível: %s\n", lang);
        return 1;
    }
    if (voice && rose_set_voice(f, voice) < 0) {
        fprintf(stderr, "voz desconhecida: %s\n", voice);
        return 1;
    }
    rose_set_rate(f, rate);
    if (pitch > 0) rose_set_pitch(f, pitch);
    rose_set_punct_level(f, level);
    if (mapfile && rose_load_voice_map(f, mapfile) < 0) {
        fprintf(stderr, "não abri o mapa %s\n", mapfile);
        return 1;
    }

    if (wavfile || play) {
        rose_set_volume(f, volume);
        pcmbuf pb = {0};
        int r = rose_synth(f, t, collect, &pb);
        if (r < 0) { fprintf(stderr, "erro: a voz não tem klatt.txt\n"); return 1; }
        int fs = rose_sample_rate(f);
        size_t wlen;
        unsigned char *wav = make_wav(pb.v, pb.n, fs, &wlen);
        if (wavfile) {
            FILE *wf = fopen(wavfile, "wb");
            if (!wf) { fprintf(stderr, "não criei %s\n", wavfile); return 1; }
            fwrite(wav, 1, wlen, wf);
            fclose(wf);
        }
#ifdef _WIN32
        if (play) PlaySoundA((LPCSTR)wav, NULL, SND_MEMORY | SND_SYNC);
#else
        if (play) fprintf(stderr, "reprodução direta só no Windows; use -w\n");
#endif
        free(wav);
        free(pb.v);
        rose_free(f);
        free(text);
        return 0;
    }

    FILE *out = stdout;
    if (outfile) {
        out = fopen(outfile, "wb");
        if (!out) { fprintf(stderr, "não criei %s\n", outfile); return 1; }
    }
    if (phon) rose_text_to_phonemes(f, t, write_file, out);
    else      rose_text_to_pho(f, t, write_file, out);
    if (out != stdout) fclose(out);

    rose_free(f);
    free(text);
    return 0;
}
