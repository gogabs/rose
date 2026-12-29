/*
 * Prosódia do inglês americano.
 *
 * Duração: regras de Klatt (1979). Cada fonema tem duração inerente e
 * mínima (phonemes.txt); fatores multiplicam a parte acima da mínima:
 * DUR = (INH - MIN) * PRCNT + MIN. O inglês tem ritmo acentual: átonas
 * encurtam muito (e a mínima cai à metade), a tônica no fim da frase alonga,
 * a vogal antes de consoante sonora fica mais longa (bead x beat).
 *
 * Entonação: declinação com um pico em cada tônica de palavra de conteúdo
 * (H*), e o acento nuclear (última tônica) decide o fim: afirmação cai,
 * pergunta de sim/não sobe, pergunta com wh- cai, vírgula sobe de leve.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"

static const phdef *P(const rose_data *d, const char *s)
{
    int i = ph_find(d, s);
    return i >= 0 ? &d->ph[i] : NULL;
}

static int isvow(const phdef *p) { return p && (p->cls == PC_VOWEL || p->cls == PC_NVOWEL); }

static int pause_ms(int brk)
{
    switch (brk) {
    case BRK_QUOTE:    return 90;
    case BRK_COMMA:    return 180;
    case BRK_SEMI:     return 260;
    case BRK_COLON:    return 260;
    case BRK_PERIOD:   return 380;
    case BRK_QUESTION: return 380;
    case BRK_EXCLAM:   return 380;
    case BRK_PARA:     return 560;
    default:           return 200;
    }
}

static void pt(seg_t *g, float pos, double f0)
{
    if (g->npt < 3) { g->pos[g->npt] = pos; g->f0[g->npt] = (float)f0; g->npt++; }
}

void prosody_phrase_en(const rose_data *d, const phvec *pv, int brk,
                       const prosody_cfg *cfg, segvec *out)
{
    int n = pv->n;
    double rate = (cfg->rate > 0.1 ? cfg->rate : 1.0) * (cfg->tempo > 0.3 ? cfg->tempo : 1.0);
    double B = cfg->pitch;
    double rg = cfg->range > 0 ? cfg->range : 1.0;
#define RG(m) (1.0 + ((m) - 1.0) * rg)
    int final = brk > BRK_QUOTE;   /* frase termina em pausa de verdade */

    if (n > 0) {
        const phdef **ph = malloc((size_t)n * sizeof *ph);
        int *wbeg = malloc((size_t)n * sizeof *wbeg), *wend = malloc((size_t)n * sizeof *wend);
        int *sylst = malloc((size_t)n * sizeof *sylst);   /* tônica da sílaba de cada fonema */
        int *wsyl = calloc((size_t)n, sizeof *wsyl), *wcont = calloc((size_t)n, sizeof *wcont);
        double *dur = malloc((size_t)n * sizeof *dur);
        for (int i = 0; i < n; i++) ph[i] = P(d, pv->v[i].s);

        /* palavras: começo, fim, sílabas, se é palavra de conteúdo (tem tônica 1) */
        for (int i = 0; i < n;) {
            int j = i + 1;
            while (j < n && !pv->v[j].wstart) j++;
            int sy = 0, ct = 0;
            for (int q = i; q < j; q++) { if (isvow(ph[q])) sy++; if (pv->v[q].stress == 1) ct = 1; }
            for (int q = i; q < j; q++) { wbeg[q] = i; wend[q] = j; wsyl[q] = sy; wcont[q] = ct; }
            i = j;
        }
        /* sílaba de cada consoante: ataque da vogal seguinte na palavra, senão
           coda da anterior */
        for (int i = 0; i < n; i++) {
            if (isvow(ph[i])) { sylst[i] = pv->v[i].stress; continue; }
            int s = -1;
            for (int q = i + 1; q < wend[i]; q++) if (isvow(ph[q])) { s = pv->v[q].stress; break; }
            if (s < 0) for (int q = i - 1; q >= wbeg[i]; q--) if (isvow(ph[q])) { s = pv->v[q].stress; break; }
            sylst[i] = s < 0 ? 0 : s;
        }
        int last_v = -1, last_st = -1, wh = 0;
        for (int i = 0; i < n; i++) {
            if (isvow(ph[i])) last_v = i;
            if (isvow(ph[i]) && pv->v[i].stress == 1) last_st = i;
            if (pv->v[i].tag & TAG_WH) wh = 1;
        }
        /* sem palavra de conteúdo (só "it is"): a última vogal faz o papel */
        if (last_st < 0) last_st = last_v;

        for (int i = 0; i < n; i++) {
            const phdef *p = ph[i];
            if (!p) { dur[i] = 60; continue; }
            double inh = p->dur, mn = p->dmin > 0 ? p->dmin : p->dur * 0.5;
            double pc = 1.0;
            int v = isvow(p);
            int st = v ? pv->v[i].stress : sylst[i];
            int in_final_syl = final && last_v >= 0 && i >= last_v - (v ? 0 : 0) && i >= last_v;
            /* sílaba final da frase inclui as consoantes depois da última vogal */
            if (!v && final && last_v >= 0 && i > last_v) in_final_syl = 1;
            const phdef *nx = i + 1 < n ? ph[i + 1] : NULL;
            const phdef *pr = i > 0 ? ph[i - 1] : NULL;
            int word_final_syl = 1;
            for (int q = i + 1; q < wend[i]; q++) if (isvow(ph[q])) { word_final_syl = 0; break; }

            if (v || (p->cls == PC_GLIDE && i > 0 && isvow(pr) && !pv->v[i].wstart)) {
                /* vogal (e a semivogal de saída do ditongo acompanha) */
                int k = v ? i : i - 1;
                int kst = pv->v[k].stress;
                int fin = EN_ON(d, EN_FINLEN);
                if (in_final_syl || (!v && final && k == last_v)) pc *= fin ? 1.04 : 1.3;   /* fim de frase */
                else pc *= 0.6;                                            /* meio de frase */
                if (!word_final_syl) pc *= 0.85;
                if (wsyl[i] > 1) pc *= 0.8;
                if (kst == 0) { pc *= 0.5; mn *= 0.5; }
                else if (kst == 2) pc *= 0.8;
                if (v) {
                    /* consoante seguinte (pula a semivogal de saída) */
                    int q = i + 1;
                    if (q < n && ph[q] && ph[q]->cls == PC_GLIDE && !pv->v[q].wstart) q++;
                    const phdef *c = q < n && !pv->v[q].wstart ? ph[q] : NULL;
                    double f = 1.0;
                    if (c) {
                        if (c->cls == PC_STOP && !c->voiced) f = 0.7;
                        else if (c->cls == PC_STOP && c->voiced) f = 1.2;
                        else if (c->cls == PC_FRICATIVE && c->voiced) f = 1.6;
                        else if (c->cls == PC_FRICATIVE || c->cls == PC_AFFRICATE) f = c->voiced ? 1.2 : 0.8;
                        else if (c->cls == PC_NASAL) f = 0.85;
                    } else if (word_final_syl && (q >= n || pv->v[q].wstart)) f = 1.2;   /* sílaba aberta no fim */
                    if (!in_final_syl) f = 1 + (f - 1) * 0.5;
                    else if (fin) f = 1 + (f - 1) * 0.4;
                    pc *= f;
                    if (nx && isvow(nx)) pc *= 1.2;
                    /* vogal + r de saída formam um núcleo só (door, car): a vogal cede tempo ao r */
                    if (i + 1 < n && !pv->v[i + 1].wstart && !strcmp(pv->v[i + 1].s, "R")) pc *= fin ? 0.6 : 0.75;
                    /* fim de frase: vogal curta (bit, bet, bat, but, put) alonga mais que a longa */
                    if (EN_ON(d, EN_FINLAX) && in_final_syl && kst &&
                        (!strcmp(pv->v[i].s, "I") || !strcmp(pv->v[i].s, "E") || !strcmp(pv->v[i].s, "{") ||
                         !strcmp(pv->v[i].s, "V") || !strcmp(pv->v[i].s, "U")))
                        pc *= 1.2;
                }
                if (!wcont[i]) pc *= 0.85;   /* palavra gramatical */
                if (!v && EN_ON(d, EN_RSOFT_END) && !strcmp(pv->v[i].s, "R")) pc *= 0.7;   /* r de saída curto */
            } else {
                if (!pv->v[i].wstart) pc *= 0.85;
                if (st == 0) pc *= 0.7;
                int cn = nx && !isvow(nx) && nx->cls != PC_GLIDE && nx->cls != PC_PAUSE && !(i + 1 < n && pv->v[i + 1].wstart);
                int cp = pr && !isvow(pr) && pr->cls != PC_GLIDE && pr->cls != PC_PAUSE && !pv->v[i].wstart;
                if (cn && cp) pc *= 0.5;
                else if (cn || cp) pc *= 0.7;
                if (in_final_syl && (p->cls == PC_NASAL || p->cls == PC_LIQUID)) pc *= EN_ON(d, EN_FINLEN) ? 1.05 : 1.4;
                if (!wcont[i]) pc *= 0.9;
            }
            double x = (inh - mn) * pc + mn;
            if (x < mn * 0.5) x = mn * 0.5;
            /* duração por classe do perfil de voz */
            {
                int cat = -1;
                if (v) cat = pv->v[i].stress ? DUR_VTON : DUR_VFIN;
                else switch (p->cls) {
                    case PC_STOP: cat = DUR_STOP; break;
                    case PC_FRICATIVE: case PC_AFFRICATE: cat = DUR_FRIC; break;
                    case PC_NASAL: cat = DUR_NASAL; break;
                    case PC_LIQUID: case PC_TAP: cat = DUR_LIQ; break;
                    case PC_RHOTIC: cat = DUR_RHO; break;
                    case PC_GLIDE: cat = DUR_GLIDE; break;
                }
                if (cat >= 0) x *= cfg->durk[cat];
                if (in_final_syl) x *= cfg->durk[DUR_FINAL];
            }
            int noisy = p->cls == PC_FRICATIVE || p->cls == PC_AFFRICATE || p->cls == PC_RHOTIC;
            x /= (noisy && rate > 1) ? pow(rate, 1.35) : rate;
            double fl = v ? 25 : p->cls == PC_TAP ? 14 : 18;
            if (rate > 1) {
                double sq = sqrt(rate);
                fl = v ? 25 / sq : noisy ? 18 / rate : fl / sq;
                if (v && fl < 16) fl = 16;
                if (fl < 9) fl = 9;
            }
            if (x < fl) x = fl;
            dur[i] = x;
        }

        /* modelos do Flite (flite_en.c): duração por som e F0 por sílaba,
           treinados em fala americana gravada */
        int fldur = EN_ON(d, EN_FLDUR) && d->fl, flf0 = EN_ON(d, EN_FLF0) && d->fl;
        int *fnp = NULL;
        float (*fpos)[3] = NULL, (*fhz)[3] = NULL;
        if (fldur || flf0) {
            double *fdur = calloc((size_t)n, sizeof *fdur);
            fnp = calloc((size_t)n, sizeof *fnp);
            fpos = calloc((size_t)n, sizeof *fpos);
            fhz = calloc((size_t)n, sizeof *fhz);
            flite_phrase(d->fl, pv, brk, brk == BRK_QUESTION && !wh, B, B * 0.16 * rg, fdur, fnp, fpos, fhz);
            for (int i = 0; fldur && i < n; i++) {
                if (!strcmp(pv->v[i].s, "4")) continue;   /* t batido: o Flite não tem; fica o do Rose */
                if (fdur[i] < -1 && i + 1 < n) {          /* ditongo: total do par, dividido como o Rose dividia */
                    double tot = -fdur[i] / rate, a = dur[i] / (dur[i] + dur[i + 1]);
                    dur[i] = tot * a;
                    dur[i + 1] = tot * (1 - a);
                    i++;
                } else if (fdur[i] > 0) dur[i] = fdur[i] / rate;
                if (dur[i] < 12) dur[i] = 12;
            }
            free(fdur);
        }

        /* grupos de entonação: frase longa sem pontuação se divide antes de
           "and", "but", "because", "which"... (TAG_CUE), com 8+ sílabas antes
           e 5+ depois; o grupo que não é o último sobe de leve no fim */
        int *grp = calloc((size_t)n, sizeof *grp);
        int ng = 1;
        {
            int total = 0, since = 0, seen = 0;
            for (int i = 0; i < n; i++) total += isvow(ph[i]);
            for (int i = 0; i < n; i++) {
                if (pv->v[i].wstart && (pv->v[i].tag & TAG_CUE) && since >= 8 && total - seen >= 5) { ng++; since = 0; }
                grp[i] = ng - 1;
                if (isvow(ph[i])) { since++; seen++; }
            }
        }
        int *gst = malloc((size_t)ng * sizeof *gst);
        double *g0 = calloc((size_t)ng, sizeof *g0), *gT = calloc((size_t)ng, sizeof *gT);
        for (int g = 0; g < ng; g++) gst[g] = -1;
        {
            double t = 0;
            for (int i = 0; i < n; i++) {
                if (isvow(ph[i]) && pv->v[i].stress == 1) gst[grp[i]] = i;
                if (i == 0 || grp[i] != grp[i - 1]) g0[grp[i]] = t;
                gT[grp[i]] += dur[i];
                t += dur[i];
            }
        }

        /* quais tônicas de conteúdo levam pico (H*). Com EN_INTON, menos picos:
           o primeiro do grupo e depois só a cada 3+ sílabas, nunca colado ao
           nuclear; as outras tônicas ficam quase no nível da linha de base */
        int inton = EN_ON(d, EN_INTON);
        unsigned char *acc = calloc((size_t)n, 1);
        {
            int since = 99, g = -1;
            for (int i = 0; i < n; i++) {
                if (!isvow(ph[i])) continue;
                if (grp[i] != g) { g = grp[i]; since = 99; }
                int cand = pv->v[i].stress == 1 && wcont[i] && i != last_st;
                if (cand && inton && last_st > i && grp[last_st] == g) {
                    int left = 0;
                    for (int j = i + 1; j < last_st; j++) left += isvow(ph[j]);
                    if (left < 2 && since != 99) cand = 0;
                }
                if (cand && (!inton || since >= 3)) { acc[i] = 1; since = 0; }
                else since++;
            }
        }

        int whq = wh && brk == BRK_QUESTION;
        int ynq = brk == BRK_QUESTION && !whq;

        /* EN_TUNE: melodia americana. Primeiro acento de cada grupo (fa) e as
           vogais depois do nuclear (npost, e a ordem de cada uma em pidx) */
        int tune = EN_ON(d, EN_TUNE) && brk != BRK_NONE && brk != BRK_QUOTE;
        int *fa = malloc((size_t)ng * sizeof *fa);
        int *pidx = calloc((size_t)n, sizeof *pidx);
        int npost = 0;
        for (int g = 0; g < ng; g++) fa[g] = -1;
        for (int i = 0; i < n; i++) {
            if (acc[i] && fa[grp[i]] < 0) fa[grp[i]] = i;
            if (last_st >= 0 && i > last_st && isvow(ph[i])) pidx[i] = npost++;
        }

        /* ROSE_EN_TONE (só para a página de diagnóstico): 0 = tom reto, 2 = dobro */
        const char *tk = getenv("ROSE_EN_TONE");
        double tonek = tk && *tk ? atof(tk) : -1;
        /* EN_WIDE: o inglês americano varia o tom bem mais que o português */
        if (EN_ON(d, EN_WIDE)) tonek = (tonek >= 0 ? tonek : 1.0) * 1.6;
        double t = 0, lastpk = 0;
        int nacc = 0;
        for (int i = 0; i < n; i++) {
            const phdef *p = ph[i];
            seg_t g;
            memset(&g, 0, sizeof g);
            strncpy(g.s, pv->v[i].s, sizeof g.s - 1);
            g.ph = ph_find(d, pv->v[i].s);
            g.dur = dur[i];
            g.stress = pv->v[i].stress == 1;
            g.wstart = pv->v[i].wstart;
            if (flf0) {
                for (int k = 0; k < fnp[i]; k++) pt(&g, fpos[i][k], fhz[i][k]);
            } else if (isvow(p)) {
                int G = grp[i];
                double frac = gT[G] > 0 ? (t - g0[G] + dur[i] / 2) / gT[G] : 0.5;
                double top = 1.06 - 0.03 * G;
                double span = (ng > 1 ? 0.14 : 0.18) * (ynq ? 0.4 : 1.0) * (inton ? 1.3 : 1.0);
                double decl = B * RG((ynq ? 1.04 : 1.0) * (top - span * frac));
                int st = pv->v[i].stress;
                int k = whq ? BRK_PERIOD : brk;
                if (tune && i == last_st) {
                    /* nuclear: pico de verdade na tônica (H* L-L%), não só queda */
                    int post = npost > 0;
                    switch (k) {
                    case BRK_QUESTION:   /* L*: tônica baixa, a subida vem depois */
                        if (post) { pt(&g, 20, decl * RG(0.92)); pt(&g, 85, decl * RG(0.95)); }
                        else { pt(&g, 30, decl * RG(0.92)); pt(&g, 95, B * RG(1.38)); }
                        break;
                    case BRK_COMMA: case BRK_SEMI: case BRK_COLON:   /* fall-rise (L-H%) */
                        if (post) { pt(&g, 15, decl * RG(1.06)); pt(&g, 55, decl * RG(1.18)); }
                        else { pt(&g, 35, decl * RG(1.18)); pt(&g, 70, decl * RG(0.95)); pt(&g, 95, decl * RG(1.05)); }
                        break;
                    default: {           /* afirmação, wh-, exclamação */
                        double pk = k == BRK_EXCLAM ? 1.34 : whq ? 1.28 : 1.24;
                        if (post) { pt(&g, 15, decl * RG(1.10)); pt(&g, 55, decl * RG(pk)); }
                        else { pt(&g, 10, decl * RG(1.10)); pt(&g, 40, decl * RG(pk)); pt(&g, 95, B * RG(0.74)); }
                    } break;
                    }
                } else if (tune && last_st >= 0 && i > last_st) {
                    /* depois do nuclear: tudo desacentuado, seguindo o tom de fronteira */
                    int lastp = pidx[i] == npost - 1;
                    switch (k) {
                    case BRK_QUESTION:   /* H-H%: sobe sílaba a sílaba até o fim */
                        pt(&g, 70, B * RG(1.0 + 0.42 * (pidx[i] + 1) / npost)); break;
                    case BRK_COMMA: case BRK_SEMI: case BRK_COLON:
                        if (lastp) { pt(&g, 30, decl * RG(0.94)); pt(&g, 90, decl * RG(1.06)); }
                        else pt(&g, 50, decl * RG(0.95));
                        break;
                    default:
                        pt(&g, 60, B * RG(lastp ? 0.72 : 0.80)); break;
                    }
                } else if (tune && !acc[i] && !(G < ng - 1 && i == gst[G]) && fa[G] >= 0 && i > fa[G]) {
                    /* chapéu: entre um acento e outro a voz fica no alto, sem vale
                       (sem ponto próprio, o F0 passa reto de um pico ao outro).
                       EN_HEADSTEP: as átonas ficam um pouco abaixo do último pico */
                    if (EN_ON(d, EN_HEADSTEP) && lastpk > 0) pt(&g, 50, lastpk * (st == 2 ? 0.98 : 0.95));
                } else if (tune && !acc[i] && !(G < ng - 1 && i == gst[G])) {
                    /* antes do primeiro acento do grupo: começa baixo e sobe para ele */
                    pt(&g, 50, decl * RG(0.94));
                } else if (i == last_st) {
                    int k = whq ? BRK_PERIOD : brk;
                    switch (k) {
                    case BRK_QUESTION:   /* L* H-H% */
                        pt(&g, 10, decl * RG(0.94)); pt(&g, 90, B * RG(1.30)); break;
                    case BRK_EXCLAM:
                        pt(&g, 10, B * RG(1.32)); pt(&g, 85, B * RG(0.86)); break;
                    case BRK_COMMA: case BRK_SEMI: case BRK_COLON:   /* L-H% de continuação */
                        pt(&g, 10, decl * RG(1.08)); pt(&g, 90, decl * RG(1.04)); break;
                    case BRK_QUOTE:
                        pt(&g, 10, decl * RG(1.1)); pt(&g, 90, decl * RG(1.04)); break;
                    case BRK_NONE:
                        pt(&g, 20, decl * RG(1.12)); pt(&g, 90, decl * RG(0.98)); break;
                    default:             /* H* L-L% */
                        pt(&g, 15, decl * RG(whq ? 1.2 : 1.14)); pt(&g, 85, B * RG(0.80)); break;
                    }
                } else if (last_st >= 0 && i > last_st) {
                    double gg;
                    switch (whq ? BRK_PERIOD : brk) {
                    case BRK_QUESTION: gg = 1.42; break;
                    case BRK_EXCLAM:   gg = 0.80; break;
                    case BRK_COMMA: case BRK_SEMI: case BRK_COLON: gg = 1.12; break;
                    case BRK_QUOTE: case BRK_NONE: gg = 0.98; break;
                    default:           gg = 0.76; break;
                    }
                    pt(&g, 60, (brk == BRK_NONE || brk == BRK_QUOTE) ? decl * RG(gg) : B * RG(gg));
                } else if (G < ng - 1 && i == gst[G]) {
                    pt(&g, 15, decl * RG(1.1));
                    pt(&g, 90, decl * RG(1.12));
                } else if (acc[i]) {
                    /* acento H*: o primeiro mais alto, os outros descem (downstep) */
                    if (inton) {
                        /* pico tardio, no fim da sílaba tônica, e cada um mais baixo */
                        double a = 1.22 * pow(0.95, nacc);
                        if (a < 1.08) a = 1.08;
                        pt(&g, 20, decl * RG(1.0 + 0.4 * (a - 1)));
                        pt(&g, 85, decl * RG(a));
                        lastpk = decl * RG(a);
                    } else {
                        double a = nacc == 0 ? 1.2 : 1.13;
                        pt(&g, 25, decl * RG(a));
                        pt(&g, 80, decl * RG(a - 0.04));
                    }
                    nacc++;
                } else if (st == 1 && wcont[i]) {
                    pt(&g, 50, decl * RG(1.01));
                } else if (st == 2) {
                    pt(&g, 50, decl * RG(1.03));
                } else {
                    pt(&g, 50, decl * RG(0.97));
                }
            }
            if (tonek >= 0)   /* diagnóstico: escala o desvio do tom (0 = tom reto) */
                for (int k = 0; k < g.npt; k++) {
                    double f = B + (g.f0[k] - B) * tonek;
                    if (f < B * 0.62) f = B * 0.62;   /* sem afundar abaixo da voz */
                    g.f0[k] = (float)f;
                }
            sv_push(out, &g);
            t += dur[i];
        }
        free(gst); free(g0); free(gT); free(grp); free(acc); free(fa); free(pidx);
        free(fnp); free(fpos); free(fhz);
        free(ph); free(wbeg); free(wend); free(sylst); free(wsyl); free(wcont); free(dur);
    }

    int nsyl = 0;
    for (int i = 0; i < n; i++) nsyl += isvow(P(d, pv->v[i].s));
    double pm = pause_ms(brk) / rate;
    pm *= 1 + 0.3 * ((nsyl > 20 ? 1.0 : nsyl / 20.0) - 0.5);
    if (pm < 20) pm = 20;
    seg_t g;
    memset(&g, 0, sizeof g);
    strcpy(g.s, "_");
    g.ph = ph_find(d, "_");
    g.dur = (int)pm;
    sv_push(out, &g);
}
