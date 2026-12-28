/*
 * Rose (Really Open Speech Engine) - sintetizador de voz (síntese de formantes)
 *
 * API pública do núcleo. O front-end transforma texto UTF-8 em uma
 * sequência de fonemas com duração e entonação, hoje no formato .pho
 * do MBROLA. O back-end próprio (TD-PSOLA) vai consumir a mesma saída.
 */
#ifndef ROSE_H
#define ROSE_H

#include <stddef.h>

#if defined(_WIN32) && defined(ROSE_BUILD_DLL)
#define ROSE_API __declspec(dllexport)
#else
#define ROSE_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rose rose;

/* Níveis de pontuação, compatíveis com os do NVDA. */
enum {
    ROSE_PUNCT_NONE = 0,
    ROSE_PUNCT_SOME = 1,
    ROSE_PUNCT_MOST = 2,
    ROSE_PUNCT_ALL  = 3
};

/* Recebe pedaços da saída. Pode ser chamada várias vezes. */
typedef void (*rose_write_fn)(void *user, const char *data, size_t len);

/* Recebe áudio PCM 16 bits mono. Devolva != 0 para interromper a fala. */
typedef int (*rose_audio_fn)(void *user, const short *pcm, size_t nsamples);

/* datadir: pasta com phonemes.txt, lexicon.txt, symbols.txt e abbrev.txt. */
ROSE_API rose *rose_new(const char *datadir, char *err, size_t errlen);
ROSE_API void  rose_free(rose *f);

/* Escolhe a voz pelo nome do perfil em <datadir>/voices/<nome>.txt
   ("ambar", "jade", "onix", "quartzo"). Redefine o tom: chame rose_set_pitch depois. */
ROSE_API int  rose_set_voice(rose *f, const char *name);

ROSE_API void rose_set_rate(rose *f, int percent);   /* 100 = normal */
ROSE_API void rose_set_pitch(rose *f, int hz);       /* F0 de base */
ROSE_API void rose_set_punct_level(rose *f, int level);

/* Relativos ao perfil de voz (100 = como no perfil), para leitores de tela:
   tom e faixa de entonação. rose_voice_pitch dá o F0 de base do perfil. */
ROSE_API void rose_set_pitch_scale(rose *f, int percent);
ROSE_API void rose_set_inflection(rose *f, int percent);
ROSE_API int  rose_voice_pitch(rose *f);

/* Idioma: "pt-BR" ou "en-US" (basta "pt"/"en"). O inglês é carregado da pasta
   irmã da passada a rose_new (data/pt-BR -> data/en-US). Devolve 0 se trocou,
   -1 se o idioma não está disponível. rose_has_language: 1 se está. */
ROSE_API int rose_set_language(rose *f, const char *lang);
ROSE_API int rose_has_language(rose *f, const char *lang);

/* Arquivo "fonema_interno fonema_da_voz" por linha. */
ROSE_API int rose_load_voice_map(rose *f, const char *path);

/* Texto -> .pho (MBROLA). Retorna 0 em caso de sucesso. */
ROSE_API int rose_text_to_pho(rose *f, const char *utf8,
                              rose_write_fn write, void *user);

/* Volume em % (100 = normal). */
ROSE_API void rose_set_volume(rose *f, int percent);

/* Taxa de amostragem do áudio gerado (Hz). */
ROSE_API int rose_sample_rate(rose *f);

/* Texto -> áudio pela síntese de formantes. 0 = ok, 1 = interrompido, <0 = erro.
   O áudio sai em blocos de até 2048 amostras, frase a frase, enquanto é gerado;
   a função de áudio devolver != 0 interrompe na hora. */
ROSE_API int rose_synth(rose *f, const char *utf8, rose_audio_fn audio, void *user);

/* Depuração: uma linha por palavra, "palavra<TAB>fonemas". */
ROSE_API int rose_text_to_phonemes(rose *f, const char *utf8,
                                   rose_write_fn write, void *user);

#ifdef __cplusplus
}
#endif

#endif
