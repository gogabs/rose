/* Carrega os arquivos de dados do idioma (texto UTF-8, editáveis). */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

static char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *buf = malloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    /* pula BOM */
    if (got >= 3 && (unsigned char)buf[0] == 0xEF &&
        (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF) {
        memmove(buf, buf + 3, got - 2);
        got -= 3;
    }
    if (len) *len = got;
    return buf;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s);
    char *r = malloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

/* Comentário: '#' seguido de espaço ou fim de linha (assim "#\t..." é o símbolo #). */
/* Número decimal com ponto, sem depender do locale: atof lê "0.70" como 0
   quando o programa que carrega a DLL ativa o pt-BR (o NVDA faz isso). */
static double num(const char *s)
{
    double sign = 1, v = 0, sc = 1;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    if (*s == '.' || *s == ',') {
        s++;
        while (*s >= '0' && *s <= '9') { sc /= 10; v += (*s++ - '0') * sc; }
    }
    if (*s == 'e' || *s == 'E') {
        int es = 1, ex = 0;
        s++;
        if (*s == '-') { es = -1; s++; } else if (*s == '+') s++;
        while (*s >= '0' && *s <= '9') ex = ex * 10 + (*s++ - '0');
        v *= pow(10, es * ex);
    }
    return sign * v;
}
static int is_comment(const char *l)
{
    return l[0] == '#' && (l[1] == ' ' || l[1] == 0 || l[1] == '#');
}

/* Itera pelas linhas úteis de um arquivo; cb devolve != 0 para abortar. */
typedef int (*line_cb)(void *ctx, char *line);

static int for_lines(const char *path, line_cb cb, void *ctx)
{
    char *buf = read_file(path, NULL);
    if (!buf) return -1;
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        char *l = p;
        size_t ln = strlen(l);
        if (ln && l[ln - 1] == '\r') l[ln - 1] = 0;
        if (*l && !is_comment(l)) {
            char *t = trim(l);
            if (*t && cb(ctx, l)) break;
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(buf);
    return 0;
}

/* ---- phonemes.txt ---- */

static int parse_class(const char *s)
{
    static const char *names[] = {
        "pause", "vowel", "nvowel", "glide", "stop", "affricate",
        "fricative", "nasal", "liquid", "tap", "rhotic"
    };
    for (int i = 0; i < (int)(sizeof names / sizeof *names); i++)
        if (!strcmp(s, names[i])) return i;
    return -1;
}

static int ph_line(void *ctx, char *line)
{
    rose_data *d = ctx;
    char sym[16], cls[32];
    int voiced, dur, dmin = 0;
    int nf = sscanf(line, "%15s %31s %d %d %d", sym, cls, &voiced, &dur, &dmin);
    if (nf < 4) return 0;
    if (nf < 5) dmin = 0;
    if (d->nph >= (int)(sizeof d->ph / sizeof *d->ph)) return 1;
    phdef *p = &d->ph[d->nph];
    int c = parse_class(cls);
    if (c < 0) return 0;
    strncpy(p->sym, sym, sizeof p->sym - 1);
    strncpy(p->out, sym, sizeof p->out - 1);
    p->cls = c;
    p->voiced = voiced;
    p->dur = dur;
    p->dmin = dmin;
    d->nph++;
    return 0;
}

int ph_find(const rose_data *d, const char *sym)
{
    for (int i = 0; i < d->nph; i++)
        if (!strcmp(d->ph[i].sym, sym)) return i;
    return -1;
}

/* ---- tabelas chave/valor (lexicon, abbrev) ---- */

typedef struct { kv *v; int n, cap; } kvvec;

static int kv_line(void *ctx, char *line)
{
    kvvec *t = ctx;
    char *s = trim(line);
    char *sp = s;
    while (*sp && *sp != ' ' && *sp != '\t') sp++;
    if (!*sp) return 0;
    *sp++ = 0;
    char *val = trim(sp);
    if (!*val) return 0;
    if (t->n == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 256;
        t->v = realloc(t->v, (size_t)t->cap * sizeof *t->v);
    }
    t->v[t->n].k = xstrdup(s);
    t->v[t->n].v = xstrdup(val);
    t->n++;
    return 0;
}

static int kv_cmp(const void *a, const void *b)
{
    return strcmp(((const kv *)a)->k, ((const kv *)b)->k);
}

const char *kv_find(const kv *t, int n, const char *key)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp(key, t[mid].k);
        if (!c) return t[mid].v;
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return NULL;
}

static int load_kv(const char *path, kv **out, int *n)
{
    kvvec t = {0};
    if (for_lines(path, kv_line, &t) < 0) return -1;
    qsort(t.v, (size_t)t.n, sizeof *t.v, kv_cmp);
    *out = t.v;
    *n = t.n;
    return 0;
}

/* ---- symbols.txt: símbolo<TAB>texto<TAB>nível[<TAB>pausa] ---- */

typedef struct { symdef *v; int n, cap; } symvec;

static int parse_level(const char *s)
{
    if (!strcmp(s, "none")) return 0;
    if (!strcmp(s, "some")) return 1;
    if (!strcmp(s, "most")) return 2;
    if (!strcmp(s, "all"))  return 3;
    if (!strcmp(s, "char")) return 4;
    return 3;
}

static int parse_brk(const char *s)
{
    if (!strcmp(s, "quote"))       return BRK_QUOTE;   /* aspas: respiro curto */
    if (!strcmp(s, "comma"))       return BRK_COMMA;
    if (!strcmp(s, "semicolon"))   return BRK_SEMI;
    if (!strcmp(s, "colon"))       return BRK_COLON;
    if (!strcmp(s, "period"))      return BRK_PERIOD;
    if (!strcmp(s, "question"))    return BRK_QUESTION;
    if (!strcmp(s, "exclamation")) return BRK_EXCLAM;
    return BRK_NONE;
}

static int sym_line(void *ctx, char *line)
{
    symvec *t = ctx;
    char *f[4] = {0};
    int nf = 0;
    char *p = line;
    while (nf < 4) {
        f[nf++] = p;
        char *tab = strchr(p, '\t');
        if (!tab) break;
        *tab = 0;
        p = tab + 1;
    }
    if (nf < 3 || !*f[0]) return 0;
    if (t->n == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 128;
        t->v = realloc(t->v, (size_t)t->cap * sizeof *t->v);
    }
    symdef *s = &t->v[t->n];
    memset(s, 0, sizeof *s);
    uint32_t *cps;
    size_t n = utf8_to_cps(f[0], strlen(f[0]), &cps);
    if (n == 0 || n > 8) { free(cps); return 0; }
    memcpy(s->cp, cps, n * sizeof *cps);
    s->len = (int)n;
    free(cps);
    s->text = xstrdup(trim(f[1]));
    s->level = parse_level(trim(f[2]));
    s->brk = nf >= 4 ? parse_brk(trim(f[3])) : BRK_NONE;
    t->n++;
    return 0;
}

/* ---- emoji.txt: "hex hex ...<TAB>nome" ---- */

typedef struct { emodef *v; int n, cap; } emovec;

static int emo_line(void *ctx, char *line)
{
    emovec *t = ctx;
    char *tab = strchr(line, '\t');
    if (!tab || line[0] == '#') return 0;
    *tab = 0;
    emodef e;
    memset(&e, 0, sizeof e);
    char *p = line;
    while (*p) {
        char *q;
        unsigned long v = strtoul(p, &q, 16);
        if (q == p) break;
        if (e.len == 16) return 0;
        e.cp[e.len++] = (uint32_t)v;
        p = q;
        while (*p == ' ') p++;
    }
    const char *nm = trim(tab + 1);
    if (!e.len || !*nm) return 0;
    if (t->n == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 1024;
        t->v = realloc(t->v, (size_t)t->cap * sizeof *t->v);
    }
    e.text = xstrdup(nm);
    t->v[t->n++] = e;
    return 0;
}

static int emo_cmp(const void *a, const void *b)
{
    const emodef *x = a, *y = b;
    for (int k = 0; k < x->len && k < y->len; k++)
        if (x->cp[k] != y->cp[k]) return x->cp[k] < y->cp[k] ? -1 : 1;
    return x->len - y->len;
}

/* ---- klatt.txt ----
 * sym F1 F2 F3 B1 B2 B3 AV AH AF A2 A3 A4 A5 A6 AB FNZ L2 L3 [flags]
 * L2/L3 "-" = sem locus; flags: v = locus velar, t = formantes transparentes
 */
static int klatt_line(void *ctx, char *line)
{
    rose_data *d = ctx;
    char *tok[24];
    int nt = 0;
    for (char *p = strtok(line, " \t"); p && nt < 24; p = strtok(NULL, " \t")) tok[nt++] = p;
    if (nt < 20) return 0;
    int i = ph_find(d, tok[0]);
    if (i < 0) return 0;
    ktarget *k = &d->kt[i];
    float v[18];
    for (int j = 0; j < 18; j++) v[j] = (tok[j + 1][0] == '-' && !tok[j + 1][1]) ? 0 : (float)num(tok[j + 1]);
    k->F[0] = v[0]; k->F[1] = v[1]; k->F[2] = v[2];
    k->B[0] = v[3]; k->B[1] = v[4]; k->B[2] = v[5];
    k->AV = v[6]; k->AH = v[7]; k->AF = v[8];
    for (int j = 0; j < 5; j++) k->A[j] = v[9 + j];
    k->AB = v[14];
    k->FNZ = v[15] > 0 ? v[15] : 270;
    k->L2 = v[16];
    k->L3 = v[17];
    k->velar = strchr(tok[19], 'v') != NULL;
    k->transp = strchr(tok[19], 't') != NULL;
    k->ok = 1;
    d->has_klatt = 1;
    return 0;
}

/* cmudict.txt: "palavra FONEMAS", grande (126 mil linhas): as chaves e os
   valores apontam para dentro do texto do arquivo, sem uma cópia por linha */
static void load_dict(rose_data *d, const char *path)
{
    char *buf = read_file(path, NULL);
    if (!buf) return;
    int cap = 0;
    for (char *p = buf; *p; p++) if (*p == '\n') cap++;
    d->dict = malloc(((size_t)cap + 1) * sizeof *d->dict);
    d->dictbuf = buf;
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        size_t ln = strlen(p);
        if (ln && p[ln - 1] == '\r') p[--ln] = 0;
        char *sp = strchr(p, ' ');
        if (*p && *p != '#' && sp && d->ndict <= cap) {
            *sp = 0;
            d->dict[d->ndict].k = p;
            d->dict[d->ndict].v = sp + 1;
            d->ndict++;
        }
        if (!nl) break;
        p = nl + 1;
    }
    qsort(d->dict, (size_t)d->ndict, sizeof *d->dict, kv_cmp);
}

/* ---- carga ---- */

static void load_cjk(rose_data *d, const char *path);

int data_load(rose_data *d, const char *dir, char *err, size_t errlen)
{
    char path[1024];
    memset(d, 0, sizeof *d);
    {
        /* idioma pelo nome da pasta: .../en-US = inglês */
        const char *b = dir + strlen(dir);
        while (b > dir && (b[-1] == '/' || b[-1] == '\\')) b--;
        const char *e = b;
        while (b > dir && b[-1] != '/' && b[-1] != '\\') b--;
        if (e - b >= 2 && (b[0] == 'e' || b[0] == 'E') && (b[1] == 'n' || b[1] == 'N') && (e - b == 2 || b[2] == '-' || b[2] == '_'))
            d->lang = LANG_EN;
    }
    d->en_feat = ~0u;
    {
        const char *off = getenv("ROSE_EN_OFF");
        /* números separados por vírgula: "1,10" */
        while (off && *off) {
            if (*off >= '0' && *off <= '9') {
                unsigned k = 0;
                while (*off >= '0' && *off <= '9') k = k * 10 + (unsigned)(*off++ - '0');
                if (k > 0 && k < 32) d->en_feat &= ~(1u << k);
            } else off++;
        }
    }

    snprintf(path, sizeof path, "%s/phonemes.txt", dir);
    if (for_lines(path, ph_line, d) < 0 || d->nph == 0) {
        if (err) snprintf(err, errlen, "não foi possível ler %s", path);
        return -1;
    }
    snprintf(path, sizeof path, "%s/lexicon.txt", dir);
    load_kv(path, &d->lex, &d->nlex);
    snprintf(path, sizeof path, "%s/vogais.txt", dir);
    load_kv(path, &d->vq, &d->nvq);
    snprintf(path, sizeof path, "%s/homografos.txt", dir);
    load_kv(path, &d->hg, &d->nhg);
    snprintf(path, sizeof path, "%s/verbos.txt", dir);
    load_kv(path, &d->vb, &d->nvb);
    snprintf(path, sizeof path, "%s/cjk.txt", dir);
    load_cjk(d, path);
    snprintf(path, sizeof path, "%s/abbrev.txt", dir);
    load_kv(path, &d->abbr, &d->nabbr);
    if (d->lang == LANG_EN) {
        snprintf(path, sizeof path, "%s/cmudict.txt", dir);
        load_dict(d, path);
        snprintf(path, sizeof path, "%s/fraco.txt", dir);
        load_kv(path, &d->weak, &d->nweak);
        snprintf(path, sizeof path, "%s/flite.txt", dir);
        d->fl = flite_load(path);
    }

    symvec sv = {0};
    snprintf(path, sizeof path, "%s/symbols.txt", dir);
    for_lines(path, sym_line, &sv);
    d->sym = sv.v;
    d->nsym = sv.n;

    emovec ev = {0};
    snprintf(path, sizeof path, "%s/emoji.txt", dir);
    for_lines(path, emo_line, &ev);
    if (ev.n) qsort(ev.v, (size_t)ev.n, sizeof *ev.v, emo_cmp);
    d->emo = ev.v;
    d->nemo = ev.n;

    snprintf(path, sizeof path, "%s/klatt.txt", dir);
    for_lines(path, klatt_line, d);
    return 0;
}

/* ---- cjk.txt: "m|j <leitura> <cp hex>..." ---- */

static int cjk_cmp(const void *a, const void *b)
{
    uint32_t x = ((const struct cjkent *)a)->cp, y = ((const struct cjkent *)b)->cp;
    return x < y ? -1 : x > y;
}

static void load_cjk(rose_data *d, const char *path)
{
    char *buf = read_file(path, NULL);
    if (!buf) return;
    d->cjstr = buf;  /* as leituras apontam para dentro do buffer */
    int capm = 0, capj = 0;
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        if ((p[0] == 'm' || p[0] == 'j') && p[1] == ' ') {
            int jp = p[0] == 'j';
            char *r = p + 2, *q = r;
            while (*q && *q != ' ') q++;
            if (*q) {
                *q++ = 0;
                while (*q) {
                    char *e;
                    unsigned long cp = strtoul(q, &e, 16);
                    if (e == q) break;
                    q = e;
                    while (*q == ' ') q++;
                    struct cjkent **t = jp ? &d->cjj : &d->cjm;
                    int *nn = jp ? &d->ncjj : &d->ncjm, *cap = jp ? &capj : &capm;
                    if (*nn == *cap) {
                        *cap = *cap ? *cap * 2 : 4096;
                        *t = realloc(*t, (size_t)*cap * sizeof **t);
                    }
                    (*t)[*nn].cp = (uint32_t)cp;
                    (*t)[*nn].r = r;
                    (*nn)++;
                }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    if (d->ncjm) qsort(d->cjm, (size_t)d->ncjm, sizeof *d->cjm, cjk_cmp);
    if (d->ncjj) qsort(d->cjj, (size_t)d->ncjj, sizeof *d->cjj, cjk_cmp);
}

const char *cjk_reading(const struct cjkent *t, int n, uint32_t cp)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (t[mid].cp == cp) return t[mid].r;
        if (t[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* ---- perfis de voz: voices/<nome>.txt, linhas "chave valor" ---- */

void klatt_cfg_default(klatt_cfg *k, prosody_cfg *p)
{
    k->oq = 0.58;
    k->rd = 0;
    k->tilt = 0.30;
    k->breath = 0;
    k->flutter = 0.006;
    k->rough = 1.0;
    k->vqvar = 1.0;
    k->bwscale = 1.0;
    k->fscale = 1.0;
    k->gain = 1.0;
    k->f4 = 3400; k->b4 = 250;
    k->f3ref = 2500;
    k->f5 = 4200; k->b5 = 300;
    k->p4 = 3400; k->p5 = 4400; k->p6 = 5300;
    k->neq = 0;          /* sem isso a equalização da voz anterior ficava */
    k->src_mix = 0;
    k->src_seq = 0;
    p->pitch = 110;
    p->range = 1.0;
    p->tempo = 1.0;
    for (int i = 0; i < DUR_N; i++) p->durk[i] = 1.0;
    p->cadence = 1.0;
    k->micro = 1.0;
}

const char *const dur_names[DUR_N] = {
    "vtonica", "vpretonica", "vatona", "oclusiva", "fricativa", "nasal", "liquida", "rotica", "semivogal", "final"
};

typedef struct {
    klatt_cfg *k;
    prosody_cfg *p;
    char table[256];
    char pulse[256];
} voice_ctx;

/* arquivo de pulso: "N L" e depois N ciclos de L amostras (derivada do fluxo
   glotal, cada ciclo começando no fechamento, pico negativo = -1) */
typedef struct { float *v; int n, cap; } fvec;

static int pulse_line(void *ctx, char *line)
{
    fvec *f = ctx;
    char *s = line;
    for (;;) {
        while (*s == ' ' || *s == '\t' || *s == '\r') s++;
        if (!*s || *s == '#') break;
        char tok[40];
        int k = 0;
        while (*s && *s != ' ' && *s != '\t' && *s != '\r') { if (k < 39) tok[k++] = *s; s++; }
        tok[k] = 0;
        if (f->n == f->cap) {
            f->cap = f->cap ? f->cap * 2 : 4096;
            float *nv = realloc(f->v, (size_t)f->cap * sizeof *nv);
            if (!nv) return -1;
            f->v = nv;
        }
        f->v[f->n++] = (float)num(tok);
    }
    return 0;
}

static int load_pulse(rose_data *d, const char *path)
{
    fvec f = {0};
    if (for_lines(path, pulse_line, &f) < 0 || f.n < 2) { free(f.v); return -1; }
    int N = (int)f.v[0], L = (int)f.v[1];
    if (N < 1 || N > 4096 || L < 16 || L > 4096 || f.n < 2 + N * L) { free(f.v); return -1; }
    float *src = malloc((size_t)N * L * sizeof *src);
    if (!src) { free(f.v); return -1; }
    memcpy(src, f.v + 2, (size_t)N * L * sizeof *src);
    free(f.v);
    free(d->src);
    d->src = src; d->src_n = N; d->src_len = L;
    return 0;
}

static int voice_line(void *ctx, char *line)
{
    voice_ctx *v = ctx;
    char key[32], val[256];
    if (sscanf(line, "%31s %255s", key, val) != 2) return 0;
    double x = num(val);
    if (!strcmp(key, "klatt")) { strncpy(v->table, val, sizeof v->table - 1); }
    else if (!strcmp(key, "pulso")) { strncpy(v->pulse, val, sizeof v->pulse - 1); }
    else if (!strcmp(key, "pulso_mix")) v->k->src_mix = x;
    else if (!strcmp(key, "pulso_seq")) v->k->src_seq = x > 0.5;
    else if (!strcmp(key, "eq")) {
        char a[40], b[40], c[40];
        if (v->k->neq < 12 && sscanf(line, "%*s %39s %39s %39s", a, b, c) == 3) {
            v->k->eq_f[v->k->neq] = num(a);
            v->k->eq_g[v->k->neq] = num(b);
            v->k->eq_q[v->k->neq] = num(c);
            v->k->neq++;
        }
    }
    else if (!strcmp(key, "pitch"))   v->p->pitch = x;
    else if (!strcmp(key, "range"))   v->p->range = x;
    else if (!strcmp(key, "tempo"))   v->p->tempo = x;
    else if (!strcmp(key, "cadencia")) v->p->cadence = x;
    else if (!strcmp(key, "dur")) {
        char nm[32], fv[40];
        if (sscanf(line, "%*s %31s %39s", nm, fv) == 2)
            for (int i = 0; i < DUR_N; i++)
                if (!strcmp(nm, dur_names[i])) {
                    double y = num(fv);
                    if (y >= 0.5 && y <= 2.0) v->p->durk[i] = y;
                }
    }
    else if (!strcmp(key, "micro"))   v->k->micro = x;
    else if (!strcmp(key, "oq"))      v->k->oq = x;
    else if (!strcmp(key, "rd"))      v->k->rd = x;
    else if (!strcmp(key, "tilt"))    v->k->tilt = x;
    else if (!strcmp(key, "breath"))  v->k->breath = x;
    else if (!strcmp(key, "flutter")) v->k->flutter = x;
    else if (!strcmp(key, "rough")) v->k->rough = x;
    else if (!strcmp(key, "vqvar")) v->k->vqvar = x;
    else if (!strcmp(key, "bwscale")) v->k->bwscale = x;
    else if (!strcmp(key, "fscale"))  v->k->fscale = x;
    else if (!strcmp(key, "gain"))    v->k->gain = x;
    else if (!strcmp(key, "f4"))      v->k->f4 = x;
    else if (!strcmp(key, "f3ref"))   v->k->f3ref = x;
    else if (!strcmp(key, "b4"))      v->k->b4 = x;
    else if (!strcmp(key, "f5"))      v->k->f5 = x;
    else if (!strcmp(key, "b5"))      v->k->b5 = x;
    else if (!strcmp(key, "p4"))      v->k->p4 = x;
    else if (!strcmp(key, "p5"))      v->k->p5 = x;
    else if (!strcmp(key, "p6"))      v->k->p6 = x;
    return 0;
}

int data_load_voice(rose_data *d, const char *dir, const char *name,
                    klatt_cfg *k, prosody_cfg *p)
{
    char path[1024];
    for (const char *c = name; *c; c++)
        if (*c == '/' || *c == '\\' || *c == '.') return -1; /* só nomes simples */
    voice_ctx v;
    memset(&v, 0, sizeof v);
    klatt_cfg tk = *k;
    prosody_cfg tp = *p;
    klatt_cfg_default(&tk, &tp);
    v.k = &tk;
    v.p = &tp;
    strcpy(v.table, "klatt.txt");
    snprintf(path, sizeof path, "%s/voices/%s.txt", dir, name);
    if (for_lines(path, voice_line, &v) < 0) return -1;
    if (strchr(v.table, '/') || strchr(v.table, '\\')) return -1;
    if (strchr(v.pulse, '/') || strchr(v.pulse, '\\')) return -1;

    ktarget save[96];
    int had = d->has_klatt;
    memcpy(save, d->kt, sizeof save);
    memset(d->kt, 0, sizeof d->kt);
    d->has_klatt = 0;
    snprintf(path, sizeof path, "%s/%s", dir, v.table);
    if (for_lines(path, klatt_line, d) < 0 || !d->has_klatt) {
        memcpy(d->kt, save, sizeof save);
        d->has_klatt = had;
        return -1;
    }
    if (v.pulse[0]) {
        snprintf(path, sizeof path, "%s/%s", dir, v.pulse);
        if (load_pulse(d, path) < 0) tk.src_mix = 0;
    } else {
        free(d->src); d->src = NULL; d->src_n = d->src_len = 0;
        tk.src_mix = 0;
    }
    tk.fs = k->fs;
    tk.volume = k->volume;
    tp.rate = p->rate;
    *k = tk;
    *p = tp;
    return 0;
}

static int map_line(void *ctx, char *line)
{
    rose_data *d = ctx;
    char a[16], b[16];
    if (sscanf(line, "%15s %15s", a, b) != 2) return 0;
    int i = ph_find(d, a);
    if (i >= 0) strncpy(d->ph[i].out, b, sizeof d->ph[i].out - 1);
    return 0;
}

int data_load_map(rose_data *d, const char *path)
{
    return for_lines(path, map_line, d);
}

void data_free(rose_data *d)
{
    for (int i = 0; i < d->nlex; i++) { free(d->lex[i].k); free(d->lex[i].v); }
    for (int i = 0; i < d->nabbr; i++) { free(d->abbr[i].k); free(d->abbr[i].v); }
    for (int i = 0; i < d->nsym; i++) free(d->sym[i].text);
    for (int i = 0; i < d->nemo; i++) free(d->emo[i].text);
    free(d->emo);
    flite_free(d->fl);
    d->fl = NULL;
    free(d->lex);
    for (int i = 0; i < d->nvq; i++) { free(d->vq[i].k); free(d->vq[i].v); }
    free(d->vq);
    for (int i = 0; i < d->nhg; i++) { free(d->hg[i].k); free(d->hg[i].v); }
    free(d->hg);
    for (int i = 0; i < d->nvb; i++) { free(d->vb[i].k); free(d->vb[i].v); }
    free(d->vb);
    free(d->dict);
    free(d->dictbuf);
    for (int i = 0; i < d->nweak; i++) { free(d->weak[i].k); free(d->weak[i].v); }
    free(d->weak);
    free(d->src);
    free(d->cjm);
    free(d->cjj);
    free(d->cjstr);
    free(d->abbr);
    free(d->sym);
    memset(d, 0, sizeof *d);
}
