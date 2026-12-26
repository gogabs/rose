#include <stdlib.h>
#include <string.h>
#include "internal.h"

struct rose {
    rose_data d;
    int level;
    prosody_cfg pc;
    klatt_cfg kc;
    char dir[1024];
    double base_pitch, base_range;  /* do perfil de voz */
    int pitch_pct, infl_pct;        /* 100 = como no perfil */
};

static void apply_scales(rose *f)
{
    f->pc.pitch = f->base_pitch * f->pitch_pct / 100.0;
    if (f->pc.pitch < 40) f->pc.pitch = 40;
    if (f->pc.pitch > 400) f->pc.pitch = 400;
    f->pc.range = f->base_range * f->infl_pct / 100.0;
}

static void remember_voice(rose *f)
{
    f->base_pitch = f->pc.pitch;
    f->base_range = f->pc.range > 0 ? f->pc.range : 1.0;
    apply_scales(f);
}

rose *rose_new(const char *datadir, char *err, size_t errlen)
{
    rose *f = calloc(1, sizeof *f);
    if (data_load(&f->d, datadir, err, errlen) < 0) { free(f); return NULL; }
    strncpy(f->dir, datadir, sizeof f->dir - 1);
    f->level = ROSE_PUNCT_SOME;
    f->pc.rate = 1.0;
    f->kc.fs = 22050;
    f->kc.volume = 1.0;
    klatt_cfg_default(&f->kc, &f->pc);
    data_load_voice(&f->d, f->dir, "ambar", &f->kc, &f->pc); /* se existir */
    f->pitch_pct = f->infl_pct = 100;
    remember_voice(f);
    return f;
}

int rose_set_voice(rose *f, const char *name)
{
    int r = data_load_voice(&f->d, f->dir, name, &f->kc, &f->pc);
    remember_voice(f);
    return r;
}

void rose_set_pitch_scale(rose *f, int percent)
{
    if (percent < 25) percent = 25;
    if (percent > 400) percent = 400;
    f->pitch_pct = percent;
    apply_scales(f);
}

void rose_set_inflection(rose *f, int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 300) percent = 300;
    f->infl_pct = percent;
    apply_scales(f);
}

int rose_voice_pitch(rose *f) { return (int)(f->base_pitch + 0.5); }

void rose_free(rose *f)
{
    if (!f) return;
    data_free(&f->d);
    free(f);
}

void rose_set_rate(rose *f, int percent)
{
    if (percent < 25) percent = 25;
    if (percent > 600) percent = 600;
    f->pc.rate = percent / 100.0;
}

void rose_set_pitch(rose *f, int hz)
{
    if (hz < 40) hz = 40;
    if (hz > 400) hz = 400;
    f->pc.pitch = hz;
    f->base_pitch = hz;
    f->pitch_pct = 100;
}

void rose_set_punct_level(rose *f, int level)
{
    if (level < 0) level = 0;
    if (level > 3) level = 3;
    f->level = level;
}

int rose_load_voice_map(rose *f, const char *path)
{
    return data_load_map(&f->d, path);
}

/* ---- pistas de entonação por palavra ---- */

static int in_words(const char *const *l, const char *w)
{
    for (int i = 0; l[i]; i++) if (!strcmp(l[i], w)) return 1;
    return 0;
}

static const char *const WH1[] = { "que", "quem", "qual", "quais", "quando", "onde", "aonde", "como",
                                   "quanto", "quanta", "quantos", "quantas", "cadê", "porque", NULL };
/* segunda palavra depois de o/por/pra/de/com...: "o que", "por que", "de onde" */
static const char *const WH_PRE[] = { "o", "por", "pra", "para", "de", "com", "em", "a", "do", "da", NULL };
static const char *const CUES[] = { "que", "porque", "quando", "onde", "se", "mas", "pois", "como",
                                    "enquanto", "embora", "para", "pra", "e", "ou", "nem", "até",
                                    "depois", "antes", "sem", "porém", "então", "caso", NULL };

static void tag_range(phvec *ph, int a, int b, int t)
{
    for (int i = a; i < b; i++) ph->v[i].tag |= (unsigned char)t;
}

/* forma verbal conhecida ou terminação de verbo (verbos.txt) */
static int verb_like(const rose_data *d, const char *w)
{
    if (kv_find(d->vb, d->nvb, w)) return 1;
    size_t n = strlen(w);
    for (int i = 0; i < d->nvb; i++) {
        const char *k = d->vb[i].k;
        if (k[0] != '-') continue;
        size_t m = strlen(k + 1);
        int stem = atoi(d->vb[i].v);
        if (n >= m + (size_t)(stem > 0 ? stem : 2) && !strcmp(w + n - m, k + 1)) return 1;
    }
    return 0;
}

/* g2p da palavra e etiquetas para a prosódia. widx: posição na frase;
   pstart: começo da palavra anterior em ph (-1 se não houver). */
static void add_word(rose *f, phvec *ph, const char *w, const char *prev, int widx, int *pstart)
{
    int st = ph->n;
    g2p_word_ctx(&f->d, w, prev, ph);
    if ((widx == 0 && in_words(WH1, w)) ||
        (widx == 1 && prev && in_words(WH_PRE, prev) && in_words(WH1, w)))
        tag_range(ph, st, ph->n, TAG_WH);
    if ((!strcmp(w, "e") || !strcmp(w, "ou")) && *pstart >= 0)
        tag_range(ph, *pstart, st, TAG_PRECONJ);
    if (widx > 0 && ph->n > st && in_words(CUES, w)) ph->v[st].tag |= TAG_CUE;
    if (widx > 0 && ph->n > st && verb_like(&f->d, w)) ph->v[st].tag |= TAG_VERB;
    *pstart = st;
}
/* Texto -> segmentos (fonema, duração, F0), com pausa inicial curta. */
static void text_to_segs(rose *f, const char *text, segvec *out)
{
    itemvec it = {0};
    normalize(&f->d, text, f->level, &it);

    seg_t g;
    memset(&g, 0, sizeof g);
    strcpy(g.s, "_");
    g.ph = ph_find(&f->d, "_");
    g.dur = 30;
    sv_push(out, &g);

    phvec ph = {0};
    const char *prev = NULL;
    int widx = 0, pstart = -1;
    for (int i = 0; i < it.n; i++) {
        if (it.v[i].type == IT_WORD) {
            add_word(f, &ph, it.v[i].text, prev, widx++, &pstart);
            prev = it.v[i].text;
        } else {
            prev = NULL;
            widx = 0;
            pstart = -1;
            g2p_postlex(&f->d, &ph);
            prosody_phrase(&f->d, &ph, it.v[i].brk, &f->pc, out);
            ph.n = 0;
        }
    }
    if (ph.n) {
        g2p_postlex(&f->d, &ph);
        prosody_phrase(&f->d, &ph, BRK_NONE, &f->pc, out);
    }
    pv_free(&ph);
    items_free(&it);
}

int rose_text_to_pho(rose *f, const char *text, rose_write_fn write, void *user)
{
    segvec s = {0};
    text_to_segs(f, text, &s);
    strbuf out;
    sb_init(&out);
    segs_to_pho(&f->d, &s, &out);
    if (out.n) write(user, out.s, out.n);
    sb_free(&out);
    sv_free(&s);
    return 0;
}

void rose_set_volume(rose *f, int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 200) percent = 200;
    f->kc.volume = percent / 100.0;
}

int rose_sample_rate(rose *f) { return f->kc.fs; }

/* Texto -> áudio, trecho a trecho: cada frase (até a pontuação) vai para o
   áudio assim que fica pronta, para o primeiro som sair logo. */
int rose_synth(rose *f, const char *text, rose_audio_fn audio, void *user)
{
    if (!f->d.has_klatt) return -1;
    f->kc.rate = f->pc.rate * (f->pc.tempo > 0.3 ? f->pc.tempo : 1.0);
    itemvec it = {0};
    normalize(&f->d, text, f->level, &it);

    segvec s = {0};
    seg_t g;
    memset(&g, 0, sizeof g);
    strcpy(g.s, "_");
    g.ph = ph_find(&f->d, "_");
    g.dur = 10;
    sv_push(&s, &g);

    phvec ph = {0};
    int r = 0;
    const char *prev = NULL;
    int widx = 0, pstart = -1;
    for (int i = 0; i < it.n && !r; i++) {
        if (it.v[i].type == IT_WORD) {
            add_word(f, &ph, it.v[i].text, prev, widx++, &pstart);
            prev = it.v[i].text;
            continue;
        }
        prev = NULL;
        widx = 0;
        pstart = -1;
        g2p_postlex(&f->d, &ph);
        prosody_phrase(&f->d, &ph, it.v[i].brk, &f->pc, &s);
        ph.n = 0;
        r = klatt_render(&f->d, &s, &f->kc, audio, user);
        s.n = 0;
    }
    if (!r && ph.n) {
        g2p_postlex(&f->d, &ph);
        prosody_phrase(&f->d, &ph, BRK_NONE, &f->pc, &s);
    }
    if (!r && s.n > 1) r = klatt_render(&f->d, &s, &f->kc, audio, user);
    pv_free(&ph);
    sv_free(&s);
    items_free(&it);
    return r;
}

static const char *brk_name(int b)
{
    static const char *n[] = { "", "aspas", "vírgula", "ponto e vírgula", "dois pontos",
                               "ponto", "interrogação", "exclamação", "parágrafo" };
    return (b >= 0 && b <= BRK_PARA) ? n[b] : "";
}

int rose_text_to_phonemes(rose *f, const char *text, rose_write_fn write, void *user)
{
    itemvec it = {0};
    normalize(&f->d, text, f->level, &it);

    /* Aplica as regras de frase e depois imprime palavra por palavra. */
    strbuf out;
    sb_init(&out);
    phvec ph = {0};
    int *starts = malloc(((size_t)it.n + 1) * sizeof *starts);
    int first = 0;
    for (int i = 0; i <= it.n; i++) {
        int end = (i == it.n) || it.v[i].type == IT_BREAK;
        if (!end) {
            starts[i] = ph.n;
            g2p_word_ctx(&f->d, it.v[i].text, i > first ? it.v[i - 1].text : NULL, &ph);
            continue;
        }
        /* quantos fonemas cada palavra gerou, antes das regras de frase */
        int nprod_end = ph.n;
        g2p_postlex(&f->d, &ph);
        int k = 0;
        for (int w = first; w < i; w++) {
            int produced = ((w + 1 < i) ? starts[w + 1] : nprod_end) - starts[w];
            sb_printf(&out, "%s\t", it.v[w].text);
            if (produced > 0 && k < ph.n) {
                int b = k + 1;
                while (b < ph.n && !ph.v[b].wstart) b++;
                for (int m = k; m < b; m++) {
                    if (ph.v[m].stress) sb_putc(&out, '\'');
                    sb_puts(&out, ph.v[m].s);
                    if (m + 1 < b) sb_putc(&out, ' ');
                }
                k = b;
            }
            sb_putc(&out, '\n');
        }
        if (i < it.n) sb_printf(&out, "| %s\n", brk_name(it.v[i].brk));
        ph.n = 0;
        first = i + 1;
    }
    if (out.n) write(user, out.s, out.n);
    free(starts);
    sb_free(&out);
    pv_free(&ph);
    items_free(&it);
    return 0;
}
