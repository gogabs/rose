/*
 * Síntese por formantes no estilo Klatt.
 *
 * 1. Regras: segmentos (fonema, duração, F0) -> quadros de parâmetros a
 *    cada 2,5 ms. Formantes seguem alvos por fonema com transições guiadas
 *    por loci (onde a consoante "puxa" F2/F3 da vogal vizinha).
 * 2. Sintetizador: fonte glotal (derivada do pulso KLGLOTT88) com
 *    inclinação espectral, vibrato lento (flutter) e aspiração modulada;
 *    ramo em cascata (polo/zero nasal + F1..F5) para sons vozeados e
 *    ramo em paralelo (F2..F6 + bypass) para fricção e explosões.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FR_MS     2.5    /* intervalo entre quadros */
/* fração aberta, inclinação, sopro etc. vêm do perfil de voz (klatt_cfg) */
#define BURST_MS  6.0
#define VOT_MS    14.0   /* oclusivas surdas do português: pouca aspiração */
#define TAP_MS    14.0   /* contato breve do tepe (caro) */

/* ganhos calibrados: vogais perto de -16 dBFS RMS, picos perto de -6 dBFS */
#define G_VOICE   1.0
#define G_ASP     0.35
#define G_CASC    0.25
#define G_PAR     0.095

/* ------------------------------------------------------------ filtros */

typedef struct { double a, b, c, z1, z2; } rsn;

static void rsn_set(rsn *r, double f, double bw, double fs)
{
    if (f > fs * 0.45) f = fs * 0.45;
    if (bw < 20) bw = 20;
    double T = 1.0 / fs;
    r->c = -exp(-2 * M_PI * bw * T);
    r->b = 2 * exp(-M_PI * bw * T) * cos(2 * M_PI * f * T);
    r->a = 1 - r->b - r->c;
}

/* ganho 1 no pico (ramo paralelo: amplitudes em dB ficam diretas) */
static void rsn_set_peak(rsn *r, double f, double bw, double fs)
{
    rsn_set(r, f, bw, fs);
    double w = 2 * M_PI * (f > fs * 0.45 ? fs * 0.45 : f) / fs;
    double re = 1 - r->b * cos(w) - r->c * cos(2 * w);
    double im = r->b * sin(w) + r->c * sin(2 * w);
    r->a = sqrt(re * re + im * im);
}

static double rsn_run(rsn *r, double x)
{
    double y = r->a * x + r->b * r->z1 + r->c * r->z2;
    r->z2 = r->z1;
    r->z1 = y;
    return y;
}

/* antirressonador (zero nasal), ganho 1 em DC */
static double anti_run(rsn *r, double x)
{
    double y = (x - r->b * r->z1 - r->c * r->z2) / r->a;
    r->z2 = r->z1;
    r->z1 = x;
    return y;
}

/* ------------------------------------------------------------ quadros */

typedef struct {
    float f0;
    float av, ah, af, ab, A[5];  /* lineares */
    float F[3], B[3];
    float fnz;
    float rd;      /* qualidade de voz do modelo LF (tensa 0,3 .. soprosa 2,7) */
    float mf;      /* microentonação: fator sobre o F0 */
    float lip;     /* arredondamento dos lábios (0..1): abaixa o chiado */
    unsigned char burst;
} kfr;

/* ------------------------------------------------------------ fonte LF
 * Modelo Liljencrants-Fant da derivada do fluxo glotal, parametrizado por Rd
 * (Fant 1995). Um ciclo por valor de Rd, pré-calculado (49 x 1024 amostras),
 * com Ee = 1 (pico negativo no fechamento). Rd maior: fase aberta mais longa,
 * fechamento mais suave, mais fundamental e menos agudos (voz soprosa).
 */
#define LF_RD0  0.3
#define LF_RDS  0.05
#define LF_NRD  49
#define LF_LEN  1024
#define LF_GAIN 1.0
static float lf_tab[LF_NRD][LF_LEN + 1];
static float lf_te[LF_NRD];
static int   lf_ready;

static void lf_build(void)
{
    for (int r = 0; r < LF_NRD; r++) {
        double Rd = LF_RD0 + LF_RDS * r;
        double Rap = (-1 + 4.8 * Rd) / 100, Rkp = (22.4 + 11.8 * Rd) / 100;
        double Rgp = Rkp * (0.5 + 1.2 * Rkp) / (0.44 * Rd - 4 * Rap * (0.5 + 1.2 * Rkp));
        double tp = 1 / (2 * Rgp), te = tp * (1 + Rkp), ta = Rap;
        if (te > 0.95) te = 0.95;
        double wg = M_PI / tp;
        /* fase de retorno: eps*ta = 1 - exp(-eps*(1-te)) */
        double eps = 1 / ta;
        for (int it = 0; it < 60; it++) eps = (1 - exp(-eps * (1 - te))) / ta;
        double ret = -(1 / (eps * ta)) * ((1 - exp(-eps * (1 - te))) / eps - (1 - te) * exp(-eps * (1 - te)));
        /* alfa tal que o fluxo volte a zero no fim do ciclo (área total nula) */
        double lo = -50, hi = 400, a = 0;
        for (int it = 0; it < 50; it++) {
            a = 0.5 * (lo + hi);
            double E0 = -1 / (exp(a * te) * sin(wg * te)), s = 0;
            int ns = 1000;
            for (int k = 0; k < ns; k++) {
                double t = te * (k + 0.5) / ns;
                s += E0 * exp(a * t) * sin(wg * t);
            }
            s *= te / ns;
            if (s + ret > 0) lo = a; else hi = a;
        }
        double E0 = -1 / (exp(a * te) * sin(wg * te));
        for (int k = 0; k <= LF_LEN; k++) {
            double t = (double)k / LF_LEN, v;
            if (t <= te) v = E0 * exp(a * t) * sin(wg * t);
            else v = -(1 / (eps * ta)) * (exp(-eps * (t - te)) - exp(-eps * (1 - te)));
            lf_tab[r][k] = (float)v;
        }
        lf_te[r] = (float)te;
    }
    lf_ready = 1;
}

/* amostra do ciclo na fase ph (0..1) com qualidade rd */
static double lf_sample(double rd, double ph)
{
    double x = (rd - LF_RD0) / LF_RDS;
    if (x < 0) x = 0;
    if (x > LF_NRD - 1.001) x = LF_NRD - 1.001;
    int r = (int)x;
    double fr = x - r, p = ph * LF_LEN;
    int k = (int)p;
    if (k >= LF_LEN) k = LF_LEN - 1;
    double fk = p - k;
    double a = lf_tab[r][k] + (lf_tab[r][k + 1] - lf_tab[r][k]) * fk;
    double b = lf_tab[r + 1][k] + (lf_tab[r + 1][k + 1] - lf_tab[r + 1][k]) * fk;
    return a + (b - a) * fr;
}

static double lf_open(double rd)
{
    double x = (rd - LF_RD0) / LF_RDS;
    if (x < 0) x = 0;
    if (x > LF_NRD - 1) x = LF_NRD - 1;
    return lf_te[(int)(x + 0.5)];
}

static float lin(float db) { return db <= 0 ? 0.f : powf(10.f, (db - 60.f) / 20.f); }

static int is_vowelish(int c) { return c == PC_VOWEL || c == PC_NVOWEL || c == PC_GLIDE; }

static int has_locus(int c, const ktarget *k)
{
    if (k->transp) return 0;
    return c == PC_STOP || c == PC_AFFRICATE || c == PC_FRICATIVE ||
           c == PC_NASAL || c == PC_LIQUID || c == PC_TAP;
}

static double trans_ms(int c)
{
    switch (c) {
    case PC_STOP:      return 45;
    case PC_AFFRICATE: return 40;
    case PC_FRICATIVE: return 35;
    case PC_NASAL:     return 35;
    case PC_LIQUID:    return 40;
    case PC_TAP:       return 30;
    case PC_GLIDE:     return 50;
    case PC_RHOTIC:    return 25;
    case PC_VOWEL:
    case PC_NVOWEL:    return 40;
    default:           return 0;
    }
}

typedef struct {
    const rose_data *d;
    const segvec *s;
    int n;
    ktarget *tg;
    int *cls, *voiced;
    double *t0, *tin, *tout;
    double noise_cut;  /* dB a menos nos chiados (fala rápida) */
    double rd_base;    /* Rd do perfil de voz; 0 = fonte antiga */
    double vqvar;      /* escala da variação de qualidade (klatt_cfg.vqvar) */
    double micro;      /* escala da microentonação */
    float *lip;        /* arredondamento por segmento */
    float (*off)[3][3]; /* inglês: deslocamento de F1-F3 no início, no fim (linear) e no fim (curva lenta, r) */
} rules;

/* ---- inglês americano: vogais que deslizam e r retroflexo ---- */

static int seg_is(const rules *r, int i, const char *s) { return i >= 0 && i < r->n && !strcmp(r->s->v[i].s, s); }

static void en_offsets(rules *r)
{
    const rose_data *d = r->d;
    int glide = EN_ON(d, EN_GLIDE), rho = EN_ON(d, EN_RHOTIC);
    for (int i = 0; i < r->n; i++) {
        float (*o)[3] = r->off[i];
        const char *s = r->s->v[i].s;
        int c = r->cls[i];
        if (c != PC_VOWEL) continue;
        float w = r->s->v[i].stress ? 1.f : 0.5f;
        if (glide) {
            float s1 = 0, s2 = 0, e1 = 0, e2 = 0;
            int nasal_next = i + 1 < r->n && r->cls[i + 1] == PC_NASAL;
            if (!strcmp(s, "i"))      { s1 = 30;  s2 = -150; e2 = 40; }          /* [Ii] */
            else if (!strcmp(s, "I")) { e1 = 30;  e2 = -120; }                   /* centraliza */
            else if (!strcmp(s, "E")) { e1 = -20; e2 = -150; }                   /* [E@] */
            else if (!strcmp(s, "{")) {
                if (nasal_next) { s1 = -170; s2 = 280; e1 = 10; e2 = -150; }    /* man, can: [e@] */
                else            { s1 = -50;  s2 = 90;  e2 = -120; }
            }
            else if (!strcmp(s, "O")) { e1 = -40; e2 = 60; }
            else if (!strcmp(s, "U")) { e2 = 120; }
            else if (!strcmp(s, "u")) { s1 = 20; s2 = 300; e2 = -80; }          /* u americano, de frente para trás */
            o[0][0] = s1 * w; o[0][1] = s2 * w; o[1][0] = e1 * w; o[1][1] = e2 * w;
        }
        /* vogal antes de r de fim de sílaba (car, more, here): o r entra devagar na vogal */
        if (rho && (seg_is(r, i + 1, "R") || (seg_is(r, i + 1, "r") && !(i + 2 < r->n && is_vowelish(r->cls[i + 2]) && !r->s->v[i + 1].wstart)))) {
            float sf = EN_ON(d, EN_RSOFT_END) ? 0.45f : 1.f;
            o[2][1] = sf * 0.25f * (1250 - r->tg[i].F[1]);
            o[2][2] = sf * 0.4f * (1650 - r->tg[i].F[2]);
        }
    }
    if (rho)
        for (int i = 0; i < r->n; i++) {
            const char *s = r->s->v[i].s;
            int soft = EN_ON(d, EN_RSOFT);
            if (!strcmp(s, "r")) {
                r->tg[i].F[2] = soft ? 1550 : 1350; r->tg[i].F[1] = soft ? 1150 : 1050;
                if (r->tg[i].L3 > 0) r->tg[i].L3 = soft ? 1600 : 1400;
            }
            else if (!strcmp(s, "3")) { r->tg[i].F[2] = soft ? 1680 : 1500; }
            else if (!strcmp(s, "R") && EN_ON(d, EN_RSOFT_END)) { r->tg[i].F[0] = 480; r->tg[i].F[1] = 1350; r->tg[i].F[2] = 1850; r->tg[i].AV -= 2; }
        }
    /* r de saída com a cor da vogal: depois de vogal anterior (here, where) o r
       fica na frente, depois de posterior (car, door) fica atrás; a altura
       acompanha a vogal. A vogal desliza para esse r, não para um r único. */
    if (rho && EN_ON(d, EN_RVOWEL))
        for (int i = 1; i < r->n; i++) {
            if (strcmp(r->s->v[i].s, "R") || r->cls[i - 1] != PC_VOWEL) continue;
            const ktarget *v = &r->tg[i - 1];
            ktarget *t = &r->tg[i];
            float f1 = 0.5f * (v->F[0] + t->F[0]), f2 = 0.5f * (v->F[1] + t->F[1]);
            float (*o)[3] = r->off[i - 1];
            /* refaz o deslize da vogal na direção do novo alvo */
            float sf = EN_ON(d, EN_RSOFT_END) ? 0.45f : 1.f;
            o[2][1] = sf * 0.25f * (f2 - v->F[1]);
            t->F[0] = f1;
            t->F[1] = f2;
        }
}

/* sonoras do inglês: quase sem voz na oclusão no começo (depois de pausa ou
   surda) e perdendo a voz no fim (antes de pausa ou surda) */
static float en_voicing(const rules *r, int i, double u, double span, int fric)
{
    if (!EN_ON(r->d, EN_DEVOICE) || !r->voiced[i]) return 1.f;
    int pre = i == 0 || r->cls[i - 1] == PC_PAUSE || !r->voiced[i - 1];
    int post = i + 1 >= r->n || r->cls[i + 1] == PC_PAUSE || !r->voiced[i + 1];
    double x = span > 0 ? u / span : 1;
    if (x > 1) x = 1;
    double g = 1, h = 1;
    if (pre) g = fric ? 0.4 + 0.6 * (x < 0.5 ? x / 0.5 : 1)          /* chiado que ganha voz */
                      : (x > 0.85 ? (x - 0.85) / 0.15 : 0);         /* oclusão muda, voz só no fim */
    if (post) h = fric ? (x < 0.3 ? 1 : x > 0.8 ? 0.15 : 1 - 0.85 * (x - 0.3) / 0.5)
                       : (x < 0.35 ? 1 : x > 0.75 ? 0 : (0.75 - x) / 0.4);
    return (float)(g < h ? g : h);
}

/* valor de F1/F2/F3 na fronteira consoante->vogal */
static float onset(const ktarget *C, int ccls, const ktarget *V, int k)
{
    if (k == 0) {
        if (ccls == PC_NASAL || ccls == PC_LIQUID || ccls == PC_TAP)
            return 0.5f * (C->F[0] + V->F[0]);
        return C->F[0] < V->F[0] ? C->F[0] : V->F[0];
    }
    float L = k == 1 ? C->L2 : C->L3;
    if (L <= 0) return 0.5f * (C->F[k] + V->F[k]);
    float kf = ccls == PC_STOP ? 0.35f :(ccls == PC_AFFRICATE || ccls == PC_FRICATIVE) ? 0.55f : 0.6f;
    return L + kf * (V->F[k] - L);
}

static float bnd_F(const rules *r, int a, int k)
{
    int b = a + 1;
    if (r->cls[a] == PC_PAUSE) return r->tg[b].F[k];
    if (r->cls[b] == PC_PAUSE) return r->tg[a].F[k];
    int la = has_locus(r->cls[a], &r->tg[a]), lb = has_locus(r->cls[b], &r->tg[b]);
    /* nh: a fronteira fica quase no locus palatal */
    if (k > 0 && la && !lb && !strcmp(r->s->v[a].s, "J")) return r->tg[a].F[k] + 0.2f * (r->tg[b].F[k] - r->tg[a].F[k]);
    if (k > 0 && !la && lb && !strcmp(r->s->v[b].s, "J")) return r->tg[b].F[k] + 0.2f * (r->tg[a].F[k] - r->tg[b].F[k]);
    if (la && !lb) return onset(&r->tg[a], r->cls[a], &r->tg[b], k);
    if (!la && lb) return onset(&r->tg[b], r->cls[b], &r->tg[a], k);
    return 0.5f * (r->tg[a].F[k] + r->tg[b].F[k]);
}

static float track(const rules *r, int i, double u, float target, float bl, float br)
{
    double dur = r->s->v[i].dur;
    /* curvas: chega rápido e assenta devagar; sai devagar e acelera */
    if (r->tin[i] > 0 && u < r->tin[i]) {
        double x = u / r->tin[i];
        return bl + (float)((target - bl) * (1 - (1 - x) * (1 - x)));
    }
    if (r->tout[i] > 0 && u > dur - r->tout[i]) {
        double x = (u - (dur - r->tout[i])) / r->tout[i];
        return target + (float)((br - target) * x * x);
    }
    return target;
}

static void prepare(rules *r)
{
    int n = r->n;
    const rose_data *d = r->d;
    double t = 0;
    for (int i = 0; i < n; i++) {
        const seg_t *g = &r->s->v[i];
        r->t0[i] = t;
        t += g->dur;
        r->cls[i] = g->ph >= 0 ? d->ph[g->ph].cls : PC_PAUSE;
        r->voiced[i] = g->ph >= 0 ? d->ph[g->ph].voiced : 0;
        if (g->ph >= 0 && d->kt[g->ph].ok) r->tg[i] = d->kt[g->ph];
        else {
            memset(&r->tg[i], 0, sizeof r->tg[i]);
            r->tg[i].F[0] = 500; r->tg[i].F[1] = 1500; r->tg[i].F[2] = 2500;
            r->tg[i].B[0] = 80;  r->tg[i].B[1] = 100;  r->tg[i].B[2] = 150;
            r->tg[i].FNZ = 270;
            if (r->cls[i] != PC_PAUSE) r->cls[i] = PC_PAUSE;
        }
    }

    /* átona antes da tônica (pretônica): vogal um pouco mais central, como na
       fala corrida (m[e]nino, p[o]rtão, c[a]beça). O centro é o "6" da voz. */
    {
        int c6 = ph_find(d, "6");
        if (c6 >= 0 && d->kt[c6].ok) {
            const ktarget *C = &d->kt[c6];
            for (int i = 0; i < n; i++) {
                const char *ps = r->s->v[i].s;
                if (r->cls[i] != PC_VOWEL || r->s->v[i].stress || ps[1] || !strchr("aeEoO", ps[0])) continue;
                int pre = 0;
                for (int j = i + 1; j < n && !r->s->v[j].wstart; j++)
                    if (r->s->v[j].stress) { pre = 1; break; }
                if (!pre) continue;
                r->tg[i].F[0] += 0.15f * (C->F[0] - r->tg[i].F[0]);
                r->tg[i].F[1] += 0.15f * (C->F[1] + 150 - r->tg[i].F[1]);
            }
        }
    }

    /* formantes transparentes e loci velares olham a vogal vizinha */
    for (int i = 0; i < n; i++) {
        ktarget *k = &r->tg[i];
        if (!k->transp && !k->velar) continue;
        int v = -1;
        if (i + 1 < n && is_vowelish(r->cls[i + 1])) v = i + 1;
        else if (i > 0 && is_vowelish(r->cls[i - 1])) v = i - 1;
        else if (i + 2 < n && is_vowelish(r->cls[i + 2])) v = i + 2;
        if (v < 0) continue;
        const ktarget *V = &r->tg[v];
        if (k->transp) {
            for (int j = 0; j < 3; j++) { k->F[j] = V->F[j]; k->B[j] = V->B[j] * 1.5f; }
        }
        if (k->velar) {
            float f2 = V->F[1];
            float L2 = f2 + 350;
            if (L2 < 1100) L2 = 1100;
            if (L2 > 2900) L2 = 2900;
            k->L2 = L2;
            k->L3 = f2 > 1700 ? L2 + 300 : 2300;
            k->F[1] = L2;
            k->F[2] = k->L3;
        }
    }

    if (r->d->lang == LANG_EN) en_offsets(r);

    /* coarticulação entre vogais através da consoante (Öhman): o locus de F2
       se desloca um pouco para as vogais vizinhas; e lábios arredondados de
       u/o (antecipados antes, mantidos depois) abaixam F2/F3 da consoante e o
       chiado (s de "su" mais grave que o de "si") */
    for (int i = 0; i < n; i++) {
        const char *ps = r->s->v[i].s;
        int c = r->cls[i];
        if (is_vowelish(c)) { r->lip[i] = strchr("uoOwUW", ps[0]) ? 1.f : 0.f; continue; }
        if (c == PC_PAUSE) continue;
        /* vogal seguinte (pula um r/l de encontro: "pra", "plu") e anterior */
        int nv = -1, pv = -1;
        if (i + 1 < n && is_vowelish(r->cls[i + 1])) nv = i + 1;
        else if (i + 2 < n && (r->cls[i + 1] == PC_TAP || r->cls[i + 1] == PC_LIQUID) && is_vowelish(r->cls[i + 2])) nv = i + 2;
        if (i > 0 && is_vowelish(r->cls[i - 1])) pv = i - 1;
        float rnd_n = nv >= 0 && strchr("uoOwUW", r->s->v[nv].s[0]) ? 1.f : 0.f;
        float rnd_p = pv >= 0 && strchr("uoOwUW", r->s->v[pv].s[0]) ? 0.5f : 0.f;
        float lp = rnd_n > rnd_p ? rnd_n : rnd_p;
        if (EN_ON(r->d, EN_RHOTIC) && !strcmp(ps, "r") && nv == i + 1) {
            float want = EN_ON(r->d, EN_RSOFT) ? 0.4f : 0.8f;
            if (lp < want) lp = want;
        }
        r->lip[i] = lp;
        ktarget *k = &r->tg[i];
        if (k->transp || !strcmp(ps, "J")) continue;
        if (k->L2 > 0 && !k->velar && (nv >= 0 || pv >= 0)) {
            float vf = nv >= 0 && pv >= 0 ? 0.5f * (r->tg[nv].F[1] + r->tg[pv].F[1])
                     : r->tg[nv >= 0 ? nv : pv].F[1];
            k->L2 += 0.12f * (vf - k->L2);
        }
        if (lp > 0) {
            if (k->L2 > 0) k->L2 *= 1 - 0.10f * lp;
            if (k->L3 > 0) k->L3 *= 1 - 0.05f * lp;
            k->F[1] *= 1 - 0.08f * lp;
            k->F[2] *= 1 - 0.05f * lp;
        }
    }

    /* pausas copiam os filtros do vizinho: sem deslizes vindos do nada.
       Do anterior quando há fala antes (a ressonância ainda está soando e
       trocar o filtro de repente dá estalo); senão do seguinte. */
    for (int i = n - 1; i >= 0; i--) {
        if (r->cls[i] != PC_PAUSE) continue;
        int src = (i > 0 && r->cls[i - 1] != PC_PAUSE) ? i - 1 : (i + 1 < n ? i + 1 : -1);
        if (src < 0) continue;
        for (int j = 0; j < 3; j++) { r->tg[i].F[j] = r->tg[src].F[j]; r->tg[i].B[j] = r->tg[src].B[j]; }
        r->tg[i].FNZ = r->tg[src].FNZ;
    }

    for (int i = 0; i < n; i++) {
        double dur = r->s->v[i].dur;
        int c = r->cls[i];
        int pc = i > 0 ? r->cls[i - 1] : PC_PAUSE;
        int nc = i + 1 < n ? r->cls[i + 1] : PC_PAUSE;
        double a, b;
        if (c == PC_VOWEL || c == PC_NVOWEL) {
            a = trans_ms(pc); b = trans_ms(nc);
            /* lh: transições curtas, senão vira semivogal ("moio") */
            if (i > 0 && !strcmp(r->s->v[i - 1].s, "L")) a = 18;
            if (i + 1 < n && !strcmp(r->s->v[i + 1].s, "L")) b = 18;
            /* nh: transição palatal longa, como um i nasal deslizando */
            if (i > 0 && !strcmp(r->s->v[i - 1].s, "J")) a = 65;
            if (i + 1 < n && !strcmp(r->s->v[i + 1].s, "J")) b = 50;
            if (EN_ON(d, EN_RHOTIC)) {
                if (i > 0 && !strcmp(r->s->v[i - 1].s, "r")) a = EN_ON(d, EN_RSOFT) ? 45 : 65;
                if (i + 1 < n && !strcmp(r->s->v[i + 1].s, "r")) b = 80;
                if (i + 1 < n && !strcmp(r->s->v[i + 1].s, "R")) b = dur * 0.6;
            }
        }
        else if (c == PC_GLIDE && !strcmp(r->s->v[i].s, "R")) { a = dur * 0.7; b = dur * 0.2; }  /* chega devagar ao r */
        else if (c == PC_GLIDE) { a = b = dur * 0.35; }  /* segura o alvo no meio */
        else if (r->tg[i].transp) { a = b = dur / 2; }
        else if (c == PC_PAUSE) { a = b = 0; }
        else { a = b = dur / 3 < 12 ? dur / 3 : 12; }
        if (a + b > dur * 0.95) {
            double sc = dur * 0.95 / (a + b);
            a *= sc;
            b *= sc;
        }
        r->tin[i] = a;
        r->tout[i] = b;
    }
}

/* amplitudes (dB) no instante u dentro do segmento i */
static void amps(const rules *r, int i, double u, float *av, float *ah, float *af,
                 float *ab, float *A, int *burst)
{
    const ktarget *k = &r->tg[i];
    double dur = r->s->v[i].dur;
    int c = r->cls[i];
    *av = *ah = *af = *ab = 0;
    for (int j = 0; j < 5; j++) A[j] = 0;
    *burst = 0;

    switch (c) {
    case PC_PAUSE:
        return;
    case PC_STOP: {
        /* explosão e aspiração mais longas quanto mais atrás o ponto de
           articulação: p curto, t médio, k longo (pista forte de ponto) */
        double bu = BURST_MS, vot = r->voiced[i] ? 0 : VOT_MS;
        switch (r->s->v[i].s[0]) {
        case 'p': bu = 5;  vot = 12; break;
        case 'b': bu = 5;  vot = 0;  break;
        case 't': bu = 11; vot = 16; break;
        case 'd': bu = 8;  vot = 0;  break;
        case 'k': bu = 18; vot = 26; break;
        case 'g': bu = 14; vot = 0;  break;
        }
        /* aspiradas do inglês (p_h, t_h, k_h): soltura com sopro longo */
        double lim = 0.6;
        if (r->s->v[i].s[1] == '_' && r->s->v[i].s[2] == 'h') {
            switch (r->s->v[i].s[0]) {
            case 'p': bu = 6;  vot = 48; break;
            case 't': bu = 11; vot = 55; break;
            case 'k': bu = 16; vot = 62; break;
            }
            lim = 0.75;
        }
        /* inglês: sem soltura (p_}, t_}, k_}: "that boy", "stop now") ou com
           fechamento de glote no lugar (t_?: "button", "what time") */
        const char *ss = r->s->v[i].s;
        if (ss[1] == '_' && (ss[2] == '}' || ss[2] == '?')) return;
        if (bu + vot > dur * lim) { double sc = dur * lim / (bu + vot); bu *= sc; vot *= sc; }
        double rel = dur - bu - vot;
        float vg = en_voicing(r, i, u, rel, 0);
        /* sonora: barra de vozeamento forte e sem queda na oclusão */
        if (u < rel) { *av = r->voiced[i] ? k->AV + (vg < 1 ? 20 * log10f(vg + 1e-3f) : 0) : 0; }
        else if (u < rel + bu) {
            /* explosão que decai: menos estalo */
            float dec = (float)(6.0 * (u - rel) / bu);
            *av = r->voiced[i] && vg > 0.5f ? k->AV : 0;
            *af = k->AF - dec; *ab = k->AB > 0 ? k->AB - dec : 0;
            for (int j = 0; j < 5; j++) A[j] = k->A[j];
            *burst = 1;
        } else { *ah = k->AH; }
        return;
    }
    case PC_TAP: {
        /* tepe: contato rápido no meio do segmento, com queda forte de amplitude */
        double c = dur < TAP_MS * 1.6 ? dur * 0.6 : TAP_MS;
        double a0 = (dur - c) / 2;
        int contact = (u >= a0 && u < a0 + c);
        *av = contact ? k->AV : 54;
        /* pequena soltura no fim do contato, como uma explosão bem fraca */
        if (u >= a0 + c && u < a0 + c + 4) {
            *af = 46; A[2] = 52; A[3] = 50;
            *burst = 1;
        }
        return;
    }
    case PC_AFFRICATE:
    {
        /* oclusão, soltura com ataque forte (como um t) e chiado que some rápido */
        double clo = dur * 0.45;
        /* sonora: só um murmúrio fraco na oclusão, pra soltura contrastar */
        if (u < clo) { *av = r->voiced[i] && en_voicing(r, i, u, clo, 0) > 0.5f ? k->AV - 14 : 0; return; }
        double x = (u - clo) / (dur - clo);
        *av = r->voiced[i] ? k->AV - 3 : 0;
        *ab = k->AB;
        for (int j = 0; j < 5; j++) A[j] = k->A[j];
        if (u < clo + 5) {
            *af = k->AF + (r->voiced[i] ? 6 : 1);
            /* estalo agudo de ponta de língua (mais contido na surda) */
            if (r->voiced[i]) { A[3] += 4; A[4] += 6; } else { A[3] += 2; A[4] += 3; }
            *burst = 1;
        } else {
            *af = k->AF - (float)(10.0 * x);
        }
        return;
    }
    default:
        *av = k->AV; *ah = k->AH; *af = k->AF; *ab = k->AB;
        for (int j = 0; j < 5; j++) A[j] = k->A[j];
        /* r depois de p/k aspirado ou de tr: começa sem voz, só sopro (pray, cry, tree) */
        if (c == PC_LIQUID && i > 0 && EN_ON(r->d, EN_TRDR) && !strcmp(r->s->v[i].s, "r")) {
            const char *pp = r->s->v[i - 1].s;
            if (!strcmp(pp, "p_h") || !strcmp(pp, "k_h") || !strcmp(pp, "t_h") || !strcmp(pp, "tS")) {
                if (u < dur * 0.55) { *av = 0; *ah = 52; }
            }
        }
        if (c == PC_FRICATIVE && r->voiced[i]) {
            float vg = en_voicing(r, i, u, dur, 1);
            if (vg < 1) { *av += 20 * log10f(vg + 1e-3f); *af += 3 * (1 - vg); }
        }
        /* vogal antes de t de glote: a voz aperta e range no fim */
        if ((c == PC_VOWEL || c == PC_GLIDE) && i + 1 < r->n && !strcmp(r->s->v[i + 1].s, "t_?") && u > dur - 30) {
            double x = (u - (dur - 30)) / 30;
            *av -= (float)(5 * x);
        }
        /* fim de frase: a voz relaxa e fica levemente soprosa */
        if ((c == PC_VOWEL || c == PC_NVOWEL) && i + 1 < r->n && r->cls[i + 1] == PC_PAUSE &&
            r->s->v[i + 1].dur >= 150 && u > dur * 0.6) {
            double x = (u - dur * 0.6) / (dur * 0.4);
            *av -= (float)(6 * x);
            if (*ah < 46 * x) *ah = (float)(46 * x);
        }
        return;
    }
}

static void smooth3(float *v, int n, const unsigned char *keep)
{
    if (n < 3) return;
    float prev = v[0];
    for (int i = 1; i < n - 1; i++) {
        float cur = v[i];
        if (!keep || !keep[i]) v[i] = 0.25f * prev + 0.5f * cur + 0.25f * v[i + 1];
        prev = cur;
    }
}

static kfr *build_frames(rules *r, double fs, int N, int *nfr_out)
{
    int n = r->n;
    double total = r->t0[n - 1] + r->s->v[n - 1].dur;
    double fr_ms = 1000.0 * N / fs;
    int nf = (int)(total / fr_ms) + 1;
    kfr *F = calloc((size_t)nf, sizeof *F);

    /* pontos de F0 absolutos */
    int np = 0;
    for (int i = 0; i < n; i++) np += r->s->v[i].npt;
    double *pt_t = malloc(((size_t)np + 1) * sizeof *pt_t), *pt_f = malloc(((size_t)np + 1) * sizeof *pt_f);
    np = 0;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < r->s->v[i].npt; k++) {
            pt_t[np] = r->t0[i] + r->s->v[i].dur * r->s->v[i].pos[k] / 100.0;
            pt_f[np] = r->s->v[i].f0[k];
            np++;
        }

    /* frase = trecho entre pausas longas; cauda = depois da última tônica de
       uma frase que termina em pausa longa (fim de frase de verdade) */
    double *ph0 = malloc((size_t)n * sizeof *ph0), *ph1 = malloc((size_t)n * sizeof *ph1);
    double *tail = malloc((size_t)n * sizeof *tail);
    for (int i = 0; i < n;) {
        int j = i;
        while (j < n && !(r->cls[j] == PC_PAUSE && r->s->v[j].dur >= 100)) j++;
        double a = r->t0[i], b = j < n ? r->t0[j] : total;
        double tl = -1;
        if (j < n && r->s->v[j].dur >= 150) {
            for (int q = j - 1; q >= i; q--)
                if ((r->cls[q] == PC_VOWEL || r->cls[q] == PC_NVOWEL) && r->s->v[q].stress) {
                    tl = r->t0[q] + 0.5 * r->s->v[q].dur;
                    break;
                }
        }
        for (int q = i; q <= j && q < n; q++) { ph0[q] = a; ph1[q] = b; tail[q] = tl; }
        i = j + 1;
    }

    int si = 0, pi = 0;
    for (int f = 0; f < nf; f++) {
        double t = f * fr_ms;
        while (si + 1 < n && t >= r->t0[si + 1]) si++;
        double u = t - r->t0[si];
        kfr *q = &F[f];

        for (int k = 0; k < 3; k++) {
            float bl = si > 0 ? bnd_F(r, si - 1, k) : r->tg[si].F[k];
            float br = si + 1 < n ? bnd_F(r, si, k) : r->tg[si].F[k];
            float tgt = r->tg[si].F[k];
            if (r->off) {
                double x = r->s->v[si].dur > 0 ? u / r->s->v[si].dur : 0;
                tgt += (float)(r->off[si][0][k] * (1 - x) + r->off[si][1][k] * x + r->off[si][2][k] * x * x);
            }
            q->F[k] = track(r, si, u, tgt, bl, br);
            float bbl = si > 0 ? 0.5f * (r->tg[si - 1].B[k] + r->tg[si].B[k]) : r->tg[si].B[k];
            float bbr = si + 1 < n ? 0.5f * (r->tg[si + 1].B[k] + r->tg[si].B[k]) : r->tg[si].B[k];
            q->B[k] = track(r, si, u, r->tg[si].B[k], bbl, bbr);
        }
        {
            float zl = si > 0 ? 0.5f * (r->tg[si - 1].FNZ + r->tg[si].FNZ) : r->tg[si].FNZ;
            float zr = si + 1 < n ? 0.5f * (r->tg[si + 1].FNZ + r->tg[si].FNZ) : r->tg[si].FNZ;
            q->fnz = track(r, si, u, r->tg[si].FNZ, zl, zr);
            /* vogal nasal começa mais oral e nasaliza ao longo do segmento */
            if (r->cls[si] == PC_NVOWEL) {
                double x = u / (0.6 * r->s->v[si].dur);
                if (x > 1) x = 1;
                q->fnz = 270.f + (q->fnz - 270.f) * (float)(0.3 + 0.7 * x);
            }
        }

        /* formantes nunca ficam parados: oscilação lenta e pequena */
        {
            double tt = t / 1000.0;
            q->F[0] *= (float)(1 + 0.012 * sin(2 * M_PI * 4.3 * tt + 0.7));
            q->F[1] *= (float)(1 + 0.010 * sin(2 * M_PI * 5.1 * tt + 2.1));
            q->F[2] *= (float)(1 + 0.008 * sin(2 * M_PI * 6.7 * tt + 4.0));
        }

        float av, ah, af, ab, A[5];
        int burst;
        amps(r, si, u, &av, &ah, &af, &ab, A, &burst);
        {
            int c = r->cls[si];
            const char *ps = r->s->v[si].s;
            int isv = c == PC_VOWEL || c == PC_NVOWEL;
            /* intensidade: tônica mais forte, átona final mais fraca */
            if (isv && av > 0) {
                int final_unstr = !r->s->v[si].stress;
                for (int j = si + 1; j < n && !r->s->v[j].wstart && final_unstr; j++)
                    if (r->cls[j] == PC_VOWEL || r->cls[j] == PC_NVOWEL) final_unstr = 0;
                if (r->s->v[si].stress) av += 2.0f;
                else if (final_unstr) av -= 2.5f;
            }
            /* microentonação: i/u um pouco mais agudos, a mais grave; tom sobe
               depois de consoante surda e afunda em/depois de sonora */
            double mf = 1;
            if (isv) {
                if (ps[0] == 'i' || ps[0] == 'u' || ps[0] == 'I') mf *= 1.03;
                else if (ps[0] == 'a' || ps[0] == '6') mf *= 0.985;
                if (si > 0) {
                    int pc = r->cls[si - 1];
                    double w = u < 40 ? 1 - u / 40 : 0;
                    int obs = pc == PC_STOP || pc == PC_FRICATIVE || pc == PC_AFFRICATE;
                    if (obs && !r->voiced[si - 1]) mf *= 1 + 0.05 * r->micro * w;
                    else if (obs && r->voiced[si - 1]) mf *= 1 - 0.05 * r->micro * w;
                    else if (pc == PC_NASAL) mf *= 1 - 0.03 * r->micro * w;
                }
                /* fim da vogal: o tom já reage à consoante que vem (sobe antes
                   de surda, desce antes de sonora) */
                if (si + 1 < n) {
                    int nc = r->cls[si + 1];
                    double du = r->s->v[si].dur, w = u > du - 30 ? (u - (du - 30)) / 30 : 0;
                    int obs = nc == PC_STOP || nc == PC_FRICATIVE || nc == PC_AFFRICATE;
                    if (obs && !r->voiced[si + 1]) mf *= 1 + 0.02 * r->micro * w;
                    else if (obs && r->voiced[si + 1]) mf *= 1 - 0.02 * r->micro * w;
                }
            } else if (c != PC_GLIDE && c != PC_PAUSE && r->voiced[si]) {
                mf *= 1 - 0.05 * r->micro;
            }
            q->mf = (float)mf;
            q->lip = r->lip[si];
        }
        /* declinação de intensidade ao longo da frase (até -3 dB) e cauda do
           fim de frase: mais fraca e soprosa, como quem solta o ar */
        if (av > 0 && ph1[si] - ph0[si] > 500) {
            double x = (t - ph0[si]) / (ph1[si] - ph0[si]);
            av -= (float)(3.0 * x);
        }
        double tx = 0;
        if (tail[si] >= 0 && t > tail[si] && ph1[si] > tail[si]) {
            tx = (t - tail[si]) / (ph1[si] - tail[si]);
            if (tx > 1) tx = 1;
            if (av > 0) {
                av -= (float)(1.5 * tx);
                float asp = av - 32 + (float)(5.0 * tx);
                if (asp > ah) ah = asp;
            }
        }
        /* ataque glotal: vogal que começa frase depois de pausa entra firme,
           com um ou dois ciclos mais graves (como "ʔ") */
        int gattack = 0;
        if ((r->cls[si] == PC_VOWEL || r->cls[si] == PC_NVOWEL) && si > 0 && r->cls[si - 1] == PC_PAUSE &&
            r->s->v[si - 1].dur >= 100 && u < 22)
            gattack = 1;
        if (gattack) q->mf *= (float)(0.86 + 0.14 * u / 22);
        /* fala rápida: chiados mais baixos, senão saltam do resto do texto */
        if (r->noise_cut > 0) {
            int c = r->cls[si];
            if (c == PC_FRICATIVE || c == PC_AFFRICATE || c == PC_RHOTIC) {
                float cut = (float)r->noise_cut;
                if (af > 0) af -= cut;
                if (ab > 0) ab -= cut;
                if (ah > 0) ah -= cut;
            }
        }
        q->av = lin(av); q->ah = lin(ah); q->af = lin(af); q->ab = lin(ab);
        for (int j = 0; j < 5; j++) q->A[j] = lin(A[j]);
        q->burst = (unsigned char)burst;

        /* qualidade de voz ao longo da frase: tônica mais tensa, consoante
           sonora e começo de frase mais frouxos, fim de frase soproso, e uma
           variação pequena por sílaba para não soar mecânico */
        if (r->rd_base > 0) {
            double rd = r->rd_base;
            int c = r->cls[si];
            double dur = r->s->v[si].dur;
            double vq = r->vqvar;
            if ((c == PC_VOWEL || c == PC_NVOWEL) && r->s->v[si].stress) rd -= 0.15 * vq;
            /* átonas mais frouxas: a final (casa, verde) bem mais, a pretônica pouco */
            else if (c == PC_VOWEL || c == PC_NVOWEL) {
                int fin = 1;
                for (int j = si + 1; j < n && !r->s->v[j].wstart && fin; j++)
                    if (r->cls[j] == PC_VOWEL || r->cls[j] == PC_NVOWEL) fin = 0;
                rd += (fin ? 0.15 : 0.05) * vq;
            }
            /* a pressão do ar cai ao longo da frase: a voz vai relaxando */
            if (ph1[si] - ph0[si] > 500) rd += 0.15 * vq * (t - ph0[si]) / (ph1[si] - ph0[si]);
            if (c != PC_VOWEL && c != PC_NVOWEL && c != PC_GLIDE && c != PC_PAUSE && r->voiced[si]) rd += 0.15;
            if ((c == PC_VOWEL || c == PC_NVOWEL || c == PC_GLIDE) && si + 1 < n && r->cls[si + 1] == PC_PAUSE &&
                r->s->v[si + 1].dur >= 150 && u > dur * 0.5)
                rd += 1.0 * (u - dur * 0.5) / (dur * 0.5);
            if (gattack) rd -= 0.35 * (1 - u / 22);
            else if (si > 0 && r->cls[si - 1] == PC_PAUSE && r->s->v[si - 1].dur >= 100 && u < 40)
                rd += 0.3 * (1 - u / 40);
            rd += 0.15 * tx;  /* cauda: um pouco mais soprosa */
            uint32_t h = (uint32_t)si * 2654435761u;
            rd += ((h >> 16) % 1000 / 1000.0 - 0.5) * 0.12;
            q->rd = (float)rd;
        }

        if (np == 0) q->f0 = 110;
        else {
            while (pi + 1 < np && t >= pt_t[pi + 1]) pi++;
            if (t <= pt_t[0]) q->f0 = (float)pt_f[0];
            else if (pi + 1 >= np) q->f0 = (float)pt_f[np - 1];
            else {
                double x = (t - pt_t[pi]) / (pt_t[pi + 1] - pt_t[pi]);
                q->f0 = (float)(pt_f[pi] + x * (pt_f[pi + 1] - pt_f[pi]));
            }
        }
    }

    /* suaviza amplitudes (sem borrar as explosões) */
    float *tmp = malloc((size_t)nf * sizeof *tmp);
    unsigned char *keep = malloc((size_t)nf);
    for (int f = 0; f < nf; f++)
        keep[f] = F[f].burst || (f > 0 && F[f - 1].burst) || (f + 1 < nf && F[f + 1].burst);
#define SM(field, passes, kp) do { \
        for (int f = 0; f < nf; f++) tmp[f] = F[f].field; \
        for (int p = 0; p < (passes); p++) smooth3(tmp, nf, (kp)); \
        for (int f = 0; f < nf; f++) F[f].field = tmp[f]; } while (0)
    SM(av, 1, NULL);
    SM(mf, 2, NULL);
    SM(lip, 6, NULL);
    /* tom mais alto, voz um pouco mais forte (~+3,5 dB por oitava): os picos
       de entonação ganham ênfase como na fala natural */
    {
        double sf = 0; int cnt = 0;
        for (int f = 0; f < nf; f++) if (F[f].av > 0) { sf += log(F[f].f0); cnt++; }
        if (cnt && r->vqvar > 0) {
            double ref = exp(sf / cnt);
            for (int f = 0; f < nf; f++)
                if (F[f].av > 0) {
                    F[f].av *= (float)pow(F[f].f0 / ref, 0.6 * r->vqvar);
                    /* tom alto vem com voz mais tensa (mais agudos), tom baixo
                       com voz mais frouxa: ~0,3 de Rd por oitava */
                    if (r->rd_base > 0) {
                        double dr = -0.3 * r->vqvar * log2(F[f].f0 / ref);
                        if (dr > 0.25) dr = 0.25;
                        if (dr < -0.25) dr = -0.25;
                        F[f].rd += (float)dr;
                    }
                }
        }
    }
    SM(rd, 3, NULL);
    for (int f = 0; f < nf; f++) F[f].f0 *= F[f].mf;
    SM(ah, 2, keep);
    SM(af, 1, keep);
    SM(ab, 1, keep);
    for (int j = 0; j < 5; j++) SM(A[j], 1, keep);
#undef SM
    free(tmp);
    free(keep);
    free(ph0); free(ph1); free(tail);
    free(pt_t);
    free(pt_f);
    *nfr_out = nf;
    return F;
}

/* ------------------------------------------------------------ síntese */

/* filtro de pico (RBJ) para a equalização de timbre */
typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } bq;

static void bq_peak(bq *f, double fc, double db, double q, double fs)
{
    if (fc > fs * 0.45) fc = fs * 0.45;
    if (q < 0.2) q = 0.2;
    double A = pow(10.0, db / 40.0), w = 2 * M_PI * fc / fs, al = sin(w) / (2 * q);
    double a0 = 1 + al / A;
    f->b0 = (1 + al * A) / a0; f->b1 = -2 * cos(w) / a0; f->b2 = (1 - al * A) / a0;
    f->a1 = -2 * cos(w) / a0;  f->a2 = (1 - al / A) / a0;
    f->x1 = f->x2 = f->y1 = f->y2 = 0;
}

static double bq_run(bq *f, double x)
{
    double y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;
    f->x2 = f->x1; f->x1 = x; f->y2 = f->y1; f->y1 = y;
    return y;
}

typedef struct {
    double fs;
    rsn np, nz, c[5], p[5];
    double pos, T0, Te, rd;
    double tilt_z, asp_z, fric_z, fric_y, hp_x, hp_y;
    double time, shim;
    uint32_t seed;
} ksynth;

static double rnd(ksynth *s)
{
    s->seed = s->seed * 1664525u + 1013904223u;
    return (s->seed >> 8) * (1.0 / 16777216.0);
}

static double gauss(ksynth *s)
{
    return (rnd(s) + rnd(s) + rnd(s) + rnd(s) - 2.0) * 1.732;
}

int klatt_render(const rose_data *d, const segvec *s, const klatt_cfg *cfg,
                 rose_audio_fn fn, void *user)
{
    if (s->n == 0) return 0;
    double fs = cfg->fs > 0 ? cfg->fs : 22050;
    int N = (int)(fs * FR_MS / 1000.0 + 0.5);

    rules r;
    memset(&r, 0, sizeof r);
    r.d = d; r.s = s; r.n = s->n;
    r.rd_base = cfg->rd;
    r.vqvar = cfg->vqvar;
    r.micro = cfg->micro > 0 ? cfg->micro : 1.0;
    if (cfg->rd > 0 && !lf_ready) lf_build();
    r.noise_cut = cfg->rate > 1 ? 4.0 * log2(cfg->rate) : 0;  /* 200%: -4 dB, 400%: -8 dB */
    if (r.noise_cut > 9) r.noise_cut = 9;
    r.tg = calloc((size_t)r.n, sizeof *r.tg);
    r.cls = calloc((size_t)r.n, sizeof *r.cls);
    r.voiced = calloc((size_t)r.n, sizeof *r.voiced);
    r.t0 = calloc((size_t)r.n, sizeof *r.t0);
    r.tin = calloc((size_t)r.n, sizeof *r.tin);
    r.tout = calloc((size_t)r.n, sizeof *r.tout);
    r.lip = calloc((size_t)r.n, sizeof *r.lip);
    if (d->lang == LANG_EN) r.off = calloc((size_t)r.n, sizeof *r.off);
    prepare(&r);
    int nf;
    kfr *F = build_frames(&r, fs, N, &nf);

    ksynth k;
    memset(&k, 0, sizeof k);
    k.fs = fs;
    k.seed = 12345;
    k.T0 = fs / 110.0;
    k.Te = cfg->oq * k.T0;
    k.rd = cfg->rd;
    k.pos = k.T0;
    k.shim = 1;

    short buf[2048];
    int nb = 0, aborted = 0;
    /* +6 dB sobre o nível antigo; os picos (tônicas, começo de vogal) passam
       por um limitador com antecipação de 3 ms em vez de estourar */
    double vol = cfg->volume * 2.5;
    enum { LA = 64 };            /* antecipação, em amostras (~3 ms a 22 kHz) */
    double dl[LA] = {0};         /* atraso: o ganho baixa antes do pico chegar */
    int dpos = 0, dfill = 0;
    double lg = 1.0;             /* ganho atual do limitador */
    const double LTH = 0.85;     /* teto: ~ -1,4 dBFS */
    const double LREL = 1.0 - 1.0 / (0.08 * fs);  /* volta em ~80 ms */
    double fsc = cfg->fscale > 0.5 ? cfg->fscale : 1.0;
    double f3ref = cfg->f3ref > 0 ? cfg->f3ref : 2500;
    double breath = cfg->breath > 0 ? pow(10.0, (cfg->breath - 60.0) / 20.0) : 0;
    kfr prev = F[0];
    bq eq[12];
    int neq = cfg->neq > 12 ? 12 : cfg->neq;
    for (int m = 0; m < neq; m++) bq_peak(&eq[m], cfg->eq_f[m], cfg->eq_g[m], cfg->eq_q[m], fs);
    /* pulso medido: ciclo médio (src_n = 1) ou ciclos reais em sequência */
    const float *src = d->src;
    int sn = d->src_n, sl = d->src_len;
    double smix = src && cfg->src_mix > 0 ? (cfg->src_mix > 1 ? 1 : cfg->src_mix) : 0;
    int ci = 0, cdir = 1;

    for (int f = 0; f < nf && !aborted; f++) {
        const kfr *q = &F[f];
        rsn_set(&k.np, 270, 100, fs);
        rsn_set(&k.nz, q->fnz, 100, fs);
        rsn_set(&k.c[0], q->F[0] * fsc, q->B[0] * cfg->bwscale, fs);
        rsn_set(&k.c[1], q->F[1] * fsc, q->B[1] * cfg->bwscale, fs);
        rsn_set(&k.c[2], q->F[2] * fsc, q->B[2] * cfg->bwscale, fs);
        {
            /* F4/F5 acompanham a vogal (sobem no i, descem no u) */
            double f3 = q->F[2] * fsc, d3 = f3 - f3ref;
            double f4 = cfg->f4 + 0.5 * d3, f5 = cfg->f5 + 0.3 * d3;
            if (f4 < f3 + 350) f4 = f3 + 350;
            if (f5 < f4 + 400) f5 = f4 + 400;
            if (f5 > fs / 2 - 600) f5 = fs / 2 - 600;
            if (f4 > f5 - 300) f4 = f5 - 300;
            rsn_set(&k.c[3], f4, cfg->b4, fs);
            rsn_set(&k.c[4], f5, cfg->b5, fs);
        }
        rsn_set_peak(&k.p[0], q->F[1] * fsc, 200, fs);
        rsn_set_peak(&k.p[1], q->F[2] * fsc, 300, fs);
        {
            double lf = 1 - 0.07 * q->lip;  /* lábios arredondados: chiado mais grave */
            rsn_set_peak(&k.p[2], cfg->p4 * lf, 400, fs);
            rsn_set_peak(&k.p[3], cfg->p5 * lf, 500, fs);
            rsn_set_peak(&k.p[4], cfg->p6 * lf, 800, fs);
        }

        for (int j = 0; j < N; j++) {
            double x = (double)j / N;
            double av = prev.av + (q->av - prev.av) * x;
            double ah = prev.ah + (q->ah - prev.ah) * x;
            double af = prev.af + (q->af - prev.af) * x;
            double ab = prev.ab + (q->ab - prev.ab) * x;
            double A[5];
            for (int m = 0; m < 5; m++) A[m] = prev.A[m] + (q->A[m] - prev.A[m]) * x;

            /* fonte glotal: novo ciclo -> novo período, com flutter e jitter */
            if (k.pos >= k.T0) {
                k.pos -= k.T0;
                double f0 = prev.f0 + (q->f0 - prev.f0) * x;
                double tt = k.time;
                double fl = (sin(2 * M_PI * 12.7 * tt) + sin(2 * M_PI * 7.1 * tt) + sin(2 * M_PI * 4.7 * tt)) / 3.0;
                /* jitter (~0,3%) e shimmer (~0,25 dB) por ciclo: voz humana nunca
                   repete o ciclo igual */
                f0 *= 1.0 + cfg->flutter * fl + 0.003 * cfg->rough * gauss(&k);
                k.shim = 1.0 + 0.03 * cfg->rough * gauss(&k);
                if (f0 < 40) f0 = 40;
                k.T0 = fs / f0;
                k.Te = cfg->oq * k.T0;
                if (cfg->rd > 0) {
                    k.rd = prev.rd + (q->rd - prev.rd) * x;
                    k.Te = lf_open(k.rd) * k.T0;
                }
                if (smix > 0 && cfg->src_seq && sn > 1) {  /* vai e volta: sem salto no fim */
                    ci += cdir;
                    if (ci >= sn) { ci = sn - 2; cdir = -1; }
                    if (ci < 0) { ci = 1; cdir = 1; }
                }
            }
            double g = 0;
            if (cfg->rd > 0) g = LF_GAIN * lf_sample(k.rd, k.pos / k.T0);
            else if (k.pos < k.Te) {
                double tau = k.pos / k.Te;
                g = 2 * tau - 3 * tau * tau;
            }
            if (smix > 0) {
                /* o ciclo gravado começa no fechamento: alinha com o te do LF */
                double ph = (k.pos - k.Te) / k.T0;
                ph -= floor(ph);
                double pp = ph * sl;
                int i0 = (int)pp;
                if (i0 >= sl) i0 = sl - 1;
                double fk = pp - i0;
                const float *cy = src + (size_t)ci * sl;
                double tv = cy[i0] + (cy[(i0 + 1) % sl] - cy[i0]) * fk;
                g = smix * tv + (1 - smix) * g;
            }
            g *= k.shim;
            k.pos += 1;
            k.time += 1.0 / fs;
            k.tilt_z = (1 - cfg->tilt) * g + cfg->tilt * k.tilt_z;

            double nse = gauss(&k);
            k.asp_z = nse + 0.6 * k.asp_z;
            double asp = k.asp_z * 0.4;
            if (av > 0.001 && k.pos > k.Te) asp *= 0.5;  /* glote fechada: menos sopro */

            double cin = G_VOICE * k.tilt_z * av + G_ASP * asp * (ah + breath * av);
            double y = rsn_run(&k.np, cin);
            y = anti_run(&k.nz, y);
            for (int m = 4; m >= 0; m--) y = rsn_run(&k.c[m], y);

            /* passa-altas suave (~500 Hz) no ruído: corta graves sem realçar agudos */
            double fr = nse * af;
            double fd = fr - k.fric_z + 0.87 * k.fric_y;
            k.fric_z = fr;
            k.fric_y = fd;
            double par = A[0] * rsn_run(&k.p[0], fd) - A[1] * rsn_run(&k.p[1], fd)
                       + A[2] * rsn_run(&k.p[2], fd) - A[3] * rsn_run(&k.p[3], fd)
                       + A[4] * rsn_run(&k.p[4], fd) + ab * fd * 0.5;

            /* a equalização medida é das partes vozeadas: só na cascata, sem mexer no chiado das consoantes */
            for (int m = 0; m < neq; m++) y = bq_run(&eq[m], y);
            double out = G_CASC * cfg->gain * y + G_PAR * par;
            double hp = out - k.hp_x + 0.995 * k.hp_y;
            k.hp_x = out;
            k.hp_y = hp;
            double in = hp * vol;
            /* pico na janela de antecipação (a amostra nova e as atrasadas) */
            double pk = fabs(in);
            for (int m = 0; m < LA; m++) if (fabs(dl[m]) > pk) pk = fabs(dl[m]);
            double tg = pk > LTH ? LTH / pk : 1.0;
            if (tg < lg) lg += (tg - lg) * (4.0 / LA);  /* desce em ~1/4 da janela */
            else lg = tg + (lg - tg) * LREL;
            double o = dl[dpos] * lg;
            dl[dpos] = in;
            dpos = (dpos + 1) % LA;
            if (dfill < LA) { dfill++; continue; }      /* enchendo o atraso */
            if (o > 0.9) o = 0.9 + 0.1 * tanh((o - 0.9) * 10);
            else if (o < -0.9) o = -0.9 + 0.1 * tanh((o + 0.9) * 10);
            buf[nb++] = (short)(o * 32767);
            if (nb == (int)(sizeof buf / sizeof *buf)) {
                if (fn(user, buf, (size_t)nb)) { aborted = 1; break; }
                nb = 0;
            }
        }
        prev = *q;
    }
    /* esvazia o atraso do limitador */
    for (int m = 0; m < dfill && !aborted; m++) {
        double o = dl[(dpos + m) % LA] * lg;
        lg = 1.0 + (lg - 1.0) * LREL;
        if (o > 0.9) o = 0.9 + 0.1 * tanh((o - 0.9) * 10);
        else if (o < -0.9) o = -0.9 + 0.1 * tanh((o + 0.9) * 10);
        buf[nb++] = (short)(o * 32767);
        if (nb == (int)(sizeof buf / sizeof *buf)) {
            if (fn(user, buf, (size_t)nb)) aborted = 1;
            nb = 0;
        }
    }
    if (!aborted && nb) aborted = fn(user, buf, (size_t)nb) != 0;

    free(F);
    free(r.tg); free(r.cls); free(r.voiced); free(r.t0); free(r.tin); free(r.tout); free(r.lip); free(r.off);
    return aborted ? 1 : 0;
}
