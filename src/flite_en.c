/*
 * Prosódia do inglês pelos modelos treinados do Flite (data/en-US/flite.txt).
 *
 * O Flite (CMU) traz, convertidos do Festival (Universidade de Edimburgo),
 * modelos treinados no Boston University FM Radio Data Corpus: uma árvore
 * (CART) que prevê a duração de cada fonema como escore z, árvores que põem os
 * acentos de tom (H*, !H*, L+H*) e os tons de fronteira (L-L%, H-H%...) em cada
 * sílaba, e uma regressão linear que dá o F0 no começo, no meio e no fim de
 * cada sílaba (Black e Hunt, ICSLP 1996).
 *
 * Este arquivo não usa código do Flite: só os modelos (os dados), lidos de
 * flite.txt, e reconstrói aqui os traços que as árvores perguntam (sílaba,
 * palavra, vizinhos, acentos), com a mesma definição do Festival.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

/* ---- dados ---- */

typedef struct { char op; int feat, no; char *s; float f; } fnode;   /* op: I (é), L (menor), F (folha) */
typedef struct { int nf; char **feat; int nn; fnode *n; } fcart;
typedef struct { char *feat; float s, m, e; char *type; } fterm;

#define FL_NPH 64
#define FL_NG 16

struct flite {
    int nph;
    char ph[FL_NPH][8];
    char pf[FL_NPH][8][4];     /* vc vlng vheight vfront vrnd ctype cplace cvox */
    float mean[FL_NPH], sd[FL_NPH];
    int ng;
    char *gcls[FL_NG];         /* nome da classe (in, to, det...) */
    char **gw[FL_NG]; int ngw[FL_NG];
    int nt; fterm *t;
    fcart dur, acc, tone;
};

static char *dupstr(const char *s) { size_t n = strlen(s) + 1; char *r = malloc(n); memcpy(r, s, n); return r; }

static int ph_idx(const struct flite *f, const char *s)
{
    for (int i = 0; i < f->nph; i++) if (!strcmp(f->ph[i], s)) return i;
    return -1;
}

struct flite *flite_load(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    struct flite *f = calloc(1, sizeof *f);
    fcart *cur = NULL;
    int cf = 0, cn = 0;
    int capt = 0;
    char line[1024];
    while (fgets(line, sizeof line, fp)) {
        size_t L = strlen(line);
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (!L || line[0] == '#') continue;
        char *tok[40]; int nt = 0;
        for (char *p = strtok(line, " "); p && nt < 40; p = strtok(NULL, " ")) tok[nt++] = p;
        if (!nt) continue;
        if (!strcmp(tok[0], "ph") && nt >= 10 && f->nph < FL_NPH) {
            int k = f->nph++;
            strncpy(f->ph[k], tok[1], 7);
            for (int j = 0; j < 8; j++) strncpy(f->pf[k][j], tok[2 + j], 3);
        } else if (!strcmp(tok[0], "dur") && nt >= 4) {
            int k = ph_idx(f, tok[1]);
            if (k >= 0) { f->mean[k] = (float)atof(tok[2]); f->sd[k] = (float)atof(tok[3]); }
        } else if (!strcmp(tok[0], "gpos") && nt >= 2 && f->ng < FL_NG) {
            int k = f->ng++;
            f->gcls[k] = dupstr(tok[1]);
            f->gw[k] = malloc((size_t)(nt - 1) * sizeof(char *));
            for (int j = 1; j < nt; j++) f->gw[k][f->ngw[k]++] = dupstr(tok[j]);
        } else if (!strcmp(tok[0], "f0lr") && nt >= 6) {
            if (f->nt == capt) { capt = capt ? capt * 2 : 64; f->t = realloc(f->t, (size_t)capt * sizeof *f->t); }
            fterm *t = &f->t[f->nt++];
            t->feat = dupstr(tok[1]);
            t->s = (float)atof(tok[2]); t->m = (float)atof(tok[3]); t->e = (float)atof(tok[4]);
            t->type = strcmp(tok[5], "-") ? dupstr(tok[5]) : NULL;
        } else if (!strcmp(tok[0], "cart") && nt >= 4) {
            cur = !strcmp(tok[1], "durz") ? &f->dur : !strcmp(tok[1], "int_accent") ? &f->acc :
                  !strcmp(tok[1], "int_tone") ? &f->tone : NULL;
            if (cur) {
                cur->nf = atoi(tok[2]); cur->nn = atoi(tok[3]);
                cur->feat = calloc((size_t)cur->nf, sizeof(char *));
                cur->n = calloc((size_t)cur->nn, sizeof(fnode));
            }
            cf = cn = 0;
        } else if (cur && !strcmp(tok[0], "feat") && nt >= 2 && cf < cur->nf) {
            cur->feat[cf++] = dupstr(tok[1]);
        } else if (cur && !strcmp(tok[0], "leaf") && nt >= 2 && cn < cur->nn) {
            fnode *x = &cur->n[cn++];
            x->op = 'F'; x->s = dupstr(tok[1]); x->f = (float)atof(tok[1]);
        } else if (cur && !strcmp(tok[0], "node") && nt >= 5 && cn < cur->nn) {
            fnode *x = &cur->n[cn++];
            x->op = !strcmp(tok[2], "LESS") ? 'L' : 'I';
            x->feat = atoi(tok[1]); x->no = atoi(tok[3]);
            x->s = dupstr(tok[4]); x->f = (float)atof(tok[4]);
        }
    }
    fclose(fp);
    if (!f->nph || !f->dur.nn || !f->acc.nn || !f->tone.nn || !f->nt) { flite_free(f); return NULL; }
    return f;
}

static void cart_free(fcart *c)
{
    for (int i = 0; i < c->nf; i++) free(c->feat[i]);
    for (int i = 0; i < c->nn; i++) free(c->n[i].s);
    free(c->feat); free(c->n);
}

void flite_free(struct flite *f)
{
    if (!f) return;
    for (int k = 0; k < f->ng; k++) {
        for (int j = 0; j < f->ngw[k]; j++) free(f->gw[k][j]);
        free(f->gw[k]); free(f->gcls[k]);
    }
    for (int i = 0; i < f->nt; i++) { free(f->t[i].feat); free(f->t[i].type); }
    free(f->t);
    cart_free(&f->dur); cart_free(&f->acc); cart_free(&f->tone);
    free(f);
}

int flite_gpos(const struct flite *f, const char *w)
{
    if (!f) return 0;
    for (int k = 0; k < f->ng; k++)
        for (int j = 1; j < f->ngw[k]; j++)
            if (!strcmp(f->gw[k][j], w)) return k + 1;
    return 0;
}

/* ---- a frase como o Festival a vê: fonemas, sílabas, palavras ---- */

typedef struct { int ph; int syl; int pv, npv; } fseg;          /* ph: índice no fonema do Flite */
typedef struct { int s0, s1, vow; int word; int stress; const char *acc, *tone; } fsyl;
typedef struct { int y0, y1; int gp; } fword;

typedef struct {
    const struct flite *f;
    fseg *S; int ns;      /* S[0] e S[ns-1]: pausa */
    fsyl *Y; int ny;
    fword *W; int nw;
    int brk;              /* 4 fim de frase, 3 vírgula */
    int ynq;
} fctx;

/* símbolo do Rose (+ semivogal de saída) -> fonema do Flite */
static const char *map_ph(const char *s, const char *next, int stress, int *eat)
{
    *eat = 0;
    if (next && !strcmp(next, "Y")) {
        if (!strcmp(s, "a")) { *eat = 1; return "ay"; }
        if (!strcmp(s, "e")) { *eat = 1; return "ey"; }
        if (!strcmp(s, "O")) { *eat = 1; return "oy"; }
    }
    if (next && !strcmp(next, "W")) {
        if (!strcmp(s, "a")) { *eat = 1; return "aw"; }
        if (!strcmp(s, "o")) { *eat = 1; return "ow"; }
    }
    static const char *const M[][2] = {
        { "i", "iy" }, { "I", "ih" }, { "e", "ey" }, { "E", "eh" }, { "{", "ae" }, { "A", "aa" },
        { "O", "ao" }, { "o", "ow" }, { "U", "uh" }, { "u", "uw" }, { "V", "ah" }, { "@", "ax" },
        { "3", "er" }, { "a", "aa" },
        { "p", "p" }, { "p_h", "p" }, { "p_}", "p" }, { "b", "b" }, { "t", "t" }, { "t_h", "t" },
        { "t_?", "t" }, { "d", "d" }, { "4", "d" }, { "k", "k" }, { "k_h", "k" }, { "k_}", "k" },
        { "g", "g" }, { "tS", "ch" }, { "dZ", "jh" }, { "f", "f" }, { "v", "v" }, { "T", "th" },
        { "D", "dh" }, { "s", "s" }, { "z", "z" }, { "S", "sh" }, { "Z", "zh" }, { "h", "hh" },
        { "m", "m" }, { "n", "n" }, { "N", "ng" }, { "l", "l" }, { "5", "l" }, { "r", "r" },
        { "R", "r" }, { "w", "w" }, { "W", "w" }, { "j", "y" }, { "Y", "y" },
    };
    (void)stress;
    /* tr/dr africados pelo Rose (tree, dress): para o modelo continuam t r / d r */
    if (next && !strcmp(next, "r")) {
        if (!strcmp(s, "tS")) return "t";
        if (!strcmp(s, "dZ")) return "d";
    }
    for (size_t k = 0; k < sizeof M / sizeof *M; k++) if (!strcmp(M[k][0], s)) return M[k][1];
    return NULL;
}

static const char *pf(const fctx *c, int k, int j) { return k < 0 || k >= c->ns ? "0" : c->f->pf[c->S[k].ph][j]; }
static int isv(const fctx *c, int k) { return pf(c, k, 0)[0] == '+'; }

/* ataque possível em inglês (para dividir sílabas: máximo ataque) */
static int legal_onset(const fctx *c, int a, int b)   /* fonemas a..b-1 */
{
    int n = b - a;
    if (n <= 1) return 1;
    const char *x = c->f->ph[c->S[a].ph];
    const char *last = c->f->ph[c->S[b - 1].ph];
    int liq = !strcmp(last, "l") || !strcmp(last, "r") || !strcmp(last, "w") || !strcmp(last, "y");
    if (n == 2) {
        if (!strcmp(x, "s") && strchr("ptkmnfwl", c->f->ph[c->S[a + 1].ph][0]) && !c->f->ph[c->S[a + 1].ph][1]) return 1;
        const char *ct = c->f->pf[c->S[a].ph][5];
        if (liq && (ct[0] == 's' || ct[0] == 'f') && strcmp(x, "ng")) {
            if ((!strcmp(x, "t") || !strcmp(x, "d") || !strcmp(x, "th")) && !strcmp(last, "l")) return 0;
            return 1;
        }
        return 0;
    }
    if (n == 3 && !strcmp(x, "s")) {
        const char *m = c->f->ph[c->S[a + 1].ph];
        return (!strcmp(m, "p") || !strcmp(m, "t") || !strcmp(m, "k")) && liq;
    }
    return 0;
}

static int build(fctx *c, const phvec *pv)
{
    int n = pv->n;
    c->S = calloc((size_t)n + 2, sizeof *c->S);
    c->Y = calloc((size_t)n + 1, sizeof *c->Y);
    c->W = calloc((size_t)n + 1, sizeof *c->W);
    int pau = ph_idx(c->f, "pau");
    if (pau < 0) return 0;
    c->S[c->ns++] = (fseg){ pau, -1, -1, 0 };
    int *wst = calloc((size_t)n + 2, sizeof *wst);   /* fonema do Flite que começa palavra */
    int *gp = calloc((size_t)n + 2, sizeof *gp);
    int *str = calloc((size_t)n + 2, sizeof *str);
    for (int i = 0; i < n;) {
        int eat;
        const char *nx = i + 1 < n && !pv->v[i + 1].wstart ? pv->v[i + 1].s : NULL;
        const char *m = map_ph(pv->v[i].s, nx, pv->v[i].stress, &eat);
        int k = m ? ph_idx(c->f, m) : -1;
        if (k < 0) { i++; continue; }   /* pausa interna ou símbolo sem par: fica fora */
        int at = c->ns++;
        c->S[at] = (fseg){ k, -1, i, 1 + eat };
        wst[at] = pv->v[i].wstart || at == 1;
        gp[at] = pv->v[i].gp;
        str[at] = pv->v[i].stress == 1;
        i += 1 + eat;
    }
    c->S[c->ns++] = (fseg){ pau, -1, -1, 0 };
    /* palavras e sílabas */
    for (int a = 1; a < c->ns - 1;) {
        int b = a + 1;
        while (b < c->ns - 1 && !wst[b]) b++;
        int w = c->nw++;
        c->W[w].gp = gp[a];
        c->W[w].y0 = c->ny;
        /* núcleos */
        int vs[64], nv = 0;
        for (int k = a; k < b && nv < 64; k++) if (isv(c, k)) vs[nv++] = k;
        if (!nv) {   /* palavra sem vogal: uma sílaba só */
            fsyl *y = &c->Y[c->ny++];
            *y = (fsyl){ a, b - 1, a, w, 0, NULL, NULL };
        } else {
            int start = a;
            for (int q = 0; q < nv; q++) {
                int end;
                if (q + 1 < nv) {
                    /* consoantes entre as vogais: o maior ataque possível vai para a próxima */
                    int c0 = vs[q] + 1, c1 = vs[q + 1];
                    int on = c1;
                    while (on > c0 && legal_onset(c, on - 1, c1)) on--;
                    end = on - 1;
                } else end = b - 1;
                fsyl *y = &c->Y[c->ny++];
                *y = (fsyl){ start, end, vs[q], w, str[vs[q]], NULL, NULL };
                start = end + 1;
            }
        }
        c->W[w].y1 = c->ny - 1;
        for (int j = c->W[w].y0; j <= c->W[w].y1; j++)
            for (int k = c->Y[j].s0; k <= c->Y[j].s1; k++) c->S[k].syl = j;
        a = b;
    }
    free(wst); free(gp); free(str);
    return c->ny > 0;
}

/* ---- traços ---- */

static char *itos(char *buf, int v) { snprintf(buf, 16, "%d", v); return buf; }

static int accented(const fctx *c, int j) { return j >= 0 && j < c->ny && (c->Y[j].acc || c->Y[j].tone); }

static int syl_break(const fctx *c, int j)
{
    const fsyl *y = &c->Y[j];
    if (j != c->W[y->word].y1) return 0;
    if (y->word == c->nw - 1) return c->brk;
    return 1;
}

static const char *sylfeat(const fctx *c, int j, const char *f, char *buf)
{
    if (j < 0 || j >= c->ny) return "0";
    const fsyl *y = &c->Y[j];
    if (!strcmp(f, "stress")) return y->stress ? "1" : "0";
    if (!strcmp(f, "accented")) return accented(c, j) ? "1" : "0";
    if (!strcmp(f, "accent")) return y->acc ? y->acc : "0";
    if (!strcmp(f, "endtone")) return y->tone ? y->tone : "0";
    if (!strcmp(f, "syl_break") || !strcmp(f, "old_syl_break")) return itos(buf, syl_break(c, j));
    if (!strcmp(f, "syl_codasize")) {
        int k = y->s1, n = 1;
        while (k >= y->s0 && !isv(c, k)) { n++; k--; }
        return itos(buf, n);
    }
    if (!strcmp(f, "syl_onsetsize")) {
        int k = y->s0, n = 0;
        while (k <= y->s1 && !isv(c, k)) { n++; k++; }
        return itos(buf, n);
    }
    if (!strcmp(f, "syl_in")) return itos(buf, j);
    if (!strcmp(f, "syl_out")) return itos(buf, c->ny - 1 - j);
    if (!strcmp(f, "ssyl_in") || !strcmp(f, "asyl_in")) {
        int a = f[0] == 'a', n = 0;
        for (int q = 0; q < j; q++) n += a ? accented(c, q) : c->Y[q].stress;
        return itos(buf, n);
    }
    if (!strcmp(f, "ssyl_out") || !strcmp(f, "asyl_out")) {
        int a = f[0] == 'a', n = 0;
        for (int q = j + 1; q < c->ny; q++) n += a ? accented(c, q) : c->Y[q].stress;
        return itos(buf, n);
    }
    if (!strcmp(f, "last_accent")) {
        int n = 0;
        for (int q = j; q >= 0; q--, n++) if (accented(c, q)) return itos(buf, n);
        return itos(buf, n);
    }
    if (!strcmp(f, "next_accent")) {
        int n = 0;
        for (int q = j + 1; q < c->ny; q++, n++) if (accented(c, q)) return itos(buf, n);
        return itos(buf, n);
    }
    if (!strcmp(f, "position_type")) {
        const fword *w = &c->W[y->word];
        if (w->y0 == w->y1) return "single";
        if (j == w->y1) return "final";
        if (j == w->y0) return "initial";
        return "mid";
    }
    /* como no Festival: última sílaba de pergunta de sim/não */
    if (!strcmp(f, "lisp_syl_yn_question")) return c->ynq && j == c->ny - 1 ? "1" : "0";
    return "0";   /* sub_phrases, EMPH e o que o Rose não sabe: padrão do Flite */
}

static const char *wordfeat(const fctx *c, int w, const char *f, char *buf)
{
    (void)buf;
    if (w < 0 || w >= c->nw) return "0";
    if (!strcmp(f, "gpos")) return c->W[w].gp ? c->f->gcls[c->W[w].gp - 1] : "content";
    if (!strcmp(f, "word_numsyls")) return itos(buf, c->W[w].y1 - c->W[w].y0 + 1);
    return "0";
}

static const char *segfeat(const fctx *c, int k, const char *f, char *buf)
{
    if (k < 0 || k >= c->ns) return "0";
    static const char *const PF[] = { "ph_vc", "ph_vlng", "ph_vheight", "ph_vfront", "ph_vrnd", "ph_ctype", "ph_cplace", "ph_cvox" };
    if (!strcmp(f, "name")) return c->f->ph[c->S[k].ph];
    for (int j = 0; j < 8; j++) if (!strcmp(f, PF[j])) return pf(c, k, j);
    int j = c->S[k].syl;
    if (j < 0) return !strcmp(f, "seg_onsetcoda") ? "coda" : "0";
    const fsyl *y = &c->Y[j];
    if (!strcmp(f, "seg_onsetcoda")) {
        for (int q = k + 1; q <= y->s1; q++) if (isv(c, q)) return "onset";
        return "coda";
    }
    if (!strcmp(f, "pos_in_syl")) return itos(buf, k - y->s0);
    if (!strcmp(f, "seg_onset_stop")) {
        for (int q = y->s0; q <= y->s1 && !isv(c, q); q++) if (pf(c, q, 5)[0] == 's') return "1";
        return "0";
    }
    if (!strcmp(f, "seg_coda_fric")) {
        for (int q = y->s1; q >= y->s0 && !isv(c, q); q--) if (pf(c, q, 5)[0] == 'f') return "1";
        return "0";
    }
    return "0";
}

/* caminho do Festival: "p.p.ph_vlng", "R:SylStructure.parent.R:Word.n.gpos"...
   nível 0 fonema, 1 sílaba, 2 palavra, 3 acima (Token: nada que o Rose saiba) */
static const char *feature(const fctx *c, int level, int idx, const char *path, char *buf)
{
    char tmp[128];
    strncpy(tmp, path, sizeof tmp - 1);
    tmp[sizeof tmp - 1] = 0;
    char *p = tmp;
    for (;;) {
        char *dot = strchr(p, '.');
        if (!dot) break;
        *dot = 0;
        if (!strncmp(p, "R:", 2)) {
            if (!strcmp(p, "R:Token")) level = level < 2 ? 2 : level;
        } else if (!strcmp(p, "parent")) {
            if (level == 0) { idx = idx >= 0 && idx < c->ns ? c->S[idx].syl : -1; level = 1; }
            else if (level == 1) { idx = idx >= 0 && idx < c->ny ? c->Y[idx].word : -1; level = 2; }
            else level = 3;
            if (idx < 0) return "0";
        } else if (!strcmp(p, "p")) idx--;
        else if (!strcmp(p, "n")) idx++;
        else return "0";
        p = dot + 1;
    }
    if (level == 0) return segfeat(c, idx, p, buf);
    if (level == 1) return sylfeat(c, idx, p, buf);
    if (level == 2) return wordfeat(c, idx, p, buf);
    return "0";
}

static const fnode *cart_run(const fctx *c, const fcart *t, int level, int idx)
{
    int nd = 0;
    char buf[16];
    for (int guard = 0; guard < 10000 && nd >= 0 && nd < t->nn; guard++) {
        const fnode *x = &t->n[nd];
        if (x->op == 'F') return x;
        const char *v = x->feat >= 0 && x->feat < t->nf ? feature(c, level, idx, t->feat[x->feat], buf) : "0";
        int r = x->op == 'L' ? atof(v) < x->f : !strcmp(v, x->s);
        nd = r ? nd + 1 : x->no;
    }
    return NULL;
}

static const char *keep(const char *s) { return s && strcmp(s, "NONE") ? s : NULL; }

void flite_phrase(const struct flite *f, const phvec *pv, int brk, int ynq,
                  double mean, double sd, double *dur, int *npt, float (*pos)[3], float (*hz)[3])
{
    for (int i = 0; i < pv->n; i++) { dur[i] = 0; npt[i] = 0; }
    if (!f || !pv->n) return;
    fctx c;
    memset(&c, 0, sizeof c);
    c.f = f;
    c.brk = brk >= BRK_PERIOD ? 4 : 3;
    c.ynq = ynq;
    if (!build(&c, pv)) { free(c.S); free(c.Y); free(c.W); return; }

    /* acentos de tom e tons de fronteira, sílaba a sílaba */
    for (int j = 0; j < c.ny; j++) {
        const fnode *a = cart_run(&c, &f->acc, 1, j);
        c.Y[j].acc = a ? keep(a->s) : NULL;
        const fnode *t = cart_run(&c, &f->tone, 1, j);
        c.Y[j].tone = t ? keep(t->s) : NULL;
    }
    if (getenv("ROSE_FLITE_DEBUG"))
        for (int j = 0; j < c.ny; j++) {
            fprintf(stderr, "syl %d:", j);
            for (int k = c.Y[j].s0; k <= c.Y[j].s1; k++) fprintf(stderr, " %s", f->ph[c.S[k].ph]);
            fprintf(stderr, "  stress %d gpos %s acc %s tone %s\n", c.Y[j].stress,
                    wordfeat(&c, c.Y[j].word, "gpos", (char[16]){0}), c.Y[j].acc ? c.Y[j].acc : "-",
                    c.Y[j].tone ? c.Y[j].tone : "-");
        }

    /* duração: escore z da árvore * desvio + média do fonema */
    for (int k = 1; k < c.ns - 1; k++) {
        const fnode *z = cart_run(&c, &f->dur, 0, k);
        if (!z) continue;
        int p = c.S[k].ph;
        double ms = 1000.0 * (z->f * f->sd[p] + f->mean[p]);
        if (ms < 15) ms = 15;
        int i = c.S[k].pv;
        if (c.S[k].npv == 2) {   /* ditongo: o Rose divide entre vogal e semivogal */
            dur[i] = -ms;        /* sinal: total do par, a dividir por quem chama */
            dur[i + 1] = -1;
        } else dur[i] = ms;
    }

    /* F0: regressão por sílaba (início, meio, fim), no espaço do modelo
       (média 170, desvio 34) e levado para a média/desvio da voz */
#define MAPF(v) ((((v) - 170.0) / 34.0) * sd + mean)
    double lend = 0;
    for (int j = 0; j < c.ny; j++) {
        double s = 0, m = 0, e = 0;
        const char *last = NULL, *v = "0";
        char buf[16];
        for (int q = 0; q < f->nt; q++) {
            const fterm *t = &f->t[q];
            if (!strcmp(t->feat, "Intercept")) { s += t->s; m += t->m; e += t->e; continue; }
            if (!last || strcmp(last, t->feat)) { v = feature(&c, 1, j, t->feat, buf); last = t->feat; }
            double x = t->type ? !strcmp(v, t->type) : atof(v);
            s += x * t->s; m += x * t->m; e += x * t->e;
        }
        if (j == 0) lend = MAPF(s);
        const fsyl *y = &c.Y[j];
        /* início: no começo da sílaba, média com o fim da anterior */
        int i0 = c.S[y->s0].pv;
        if (i0 >= 0 && npt[i0] < 3) { pos[i0][npt[i0]] = 0; hz[i0][npt[i0]] = (float)((MAPF(s) + lend) / 2); npt[i0]++; }
        /* meio: no meio da vogal (no ditongo, perto do fim da parte vocálica) */
        int iv = c.S[y->vow].pv;
        if (iv >= 0 && npt[iv] < 3) { pos[iv][npt[iv]] = c.S[y->vow].npv == 2 ? 80 : 50; hz[iv][npt[iv]] = (float)MAPF(m); npt[iv]++; }
        lend = MAPF(e);
        if (j == c.ny - 1) {   /* antes da pausa: o fim também vira ponto */
            int i1 = c.S[y->s1].pv + c.S[y->s1].npv - 1;
            if (i1 >= 0 && npt[i1] < 3) { pos[i1][npt[i1]] = 100; hz[i1][npt[i1]] = (float)lend; npt[i1]++; }
        }
    }
#undef MAPF
    free(c.S); free(c.Y); free(c.W);
}
