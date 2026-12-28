package io.github.gogabs.rose;

import android.content.SharedPreferences;
import android.media.AudioFormat;
import android.preference.PreferenceManager;
import android.speech.tts.SynthesisCallback;
import android.speech.tts.SynthesisRequest;
import android.speech.tts.TextToSpeech;
import android.speech.tts.TextToSpeechService;
import android.speech.tts.Voice;
import android.util.Log;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;

/** Serviço de TTS do sistema: TalkBack, leitores e qualquer app que use TextToSpeech. */
public class RoseTtsService extends TextToSpeechService {
    private static final String TAG = "Rose";
    static final String PREF_VOICE = "voice";
    static final String PREF_RATE = "rate";          // multiplicador extra, %
    static final String PREF_INFLECTION = "inflection";
    private static final String LANG = "por", COUNTRY = "BRA";
    private static final String LANG_EN = "eng", COUNTRY_EN = "USA";
    /** idioma carregado por último (onLoadLanguage), para onGetLanguage */
    private volatile boolean english;

    private RoseEngine engine;
    private volatile boolean stopRequested;
    private SharedPreferences prefs;

    @Override
    public void onCreate() {
        Voices.installCrashHandler(this);
        prefs = PreferenceManager.getDefaultSharedPreferences(this);
        try {
            engine = new RoseEngine(this, 4096);
            Voices.clear(this, Voices.ENGINE_FILE);
        } catch (Throwable e) {   // UnsatisfiedLinkError não é Exception
            Log.e(TAG, "falha ao iniciar o motor", e);
            Voices.save(this, Voices.ENGINE_FILE, Voices.trace(e));
        }
        super.onCreate();   // depois do motor: o super já pode consultar idiomas
    }

    @Override
    public void onDestroy() {
        super.onDestroy();
        if (engine != null) engine.close();
    }

    // ---- idiomas ----

    static boolean isEnglish(String lang) {
        return LANG_EN.equalsIgnoreCase(lang) || "en".equalsIgnoreCase(lang);
    }

    static boolean isPortuguese(String lang) {
        return LANG.equalsIgnoreCase(lang) || "pt".equalsIgnoreCase(lang);
    }

    @Override
    protected int onIsLanguageAvailable(String lang, String country, String variant) {
        if (isPortuguese(lang)) {
            if (COUNTRY.equalsIgnoreCase(country) || "BR".equalsIgnoreCase(country))
                return TextToSpeech.LANG_COUNTRY_AVAILABLE;
            return TextToSpeech.LANG_AVAILABLE;
        }
        if (isEnglish(lang)) {
            if (COUNTRY_EN.equalsIgnoreCase(country) || "US".equalsIgnoreCase(country))
                return TextToSpeech.LANG_COUNTRY_AVAILABLE;
            return TextToSpeech.LANG_AVAILABLE;
        }
        return TextToSpeech.LANG_NOT_SUPPORTED;
    }

    @Override
    protected String[] onGetLanguage() {
        return english ? new String[] { LANG_EN, COUNTRY_EN, "" } : new String[] { LANG, COUNTRY, "" };
    }

    @Override
    protected int onLoadLanguage(String lang, String country, String variant) {
        int r = onIsLanguageAvailable(lang, country, variant);
        if (r >= 0) english = isEnglish(lang);
        return r;
    }

    // ---- vozes (API 21+) ----

    static String voiceName(String profile) { return "pt-BR-x-rose-" + profile; }

    static String voiceNameEn(String profile) { return "en-US-x-rose-" + profile; }

    static String profileOf(String voiceName) {
        if (voiceName == null) return null;
        String p = voiceName.startsWith("pt-BR-x-rose-") || voiceName.startsWith("en-US-x-rose-")
                ? voiceName.substring(13) : voiceName;
        return Voices.index(p) >= 0 ? p : null;
    }

    @Override
    public List<Voice> onGetVoices() {
        List<Voice> l = new ArrayList<>();
        Locale br = new Locale("pt", "BR"), us = new Locale("en", "US");
        for (String v : Voices.NAMES)
            l.add(new Voice(voiceName(v), br, Voice.QUALITY_NORMAL, Voice.LATENCY_VERY_LOW,
                    false, new HashSet<String>()));
        for (String v : Voices.NAMES)
            l.add(new Voice(voiceNameEn(v), us, Voice.QUALITY_NORMAL, Voice.LATENCY_VERY_LOW,
                    false, new HashSet<String>()));
        return l;
    }

    @Override
    public int onIsValidVoiceName(String name) {
        return profileOf(name) != null ? TextToSpeech.SUCCESS : TextToSpeech.ERROR;
    }

    @Override
    public int onLoadVoice(String name) {
        return onIsValidVoiceName(name);
    }

    @Override
    public String onGetDefaultVoiceNameFor(String lang, String country, String variant) {
        if (onIsLanguageAvailable(lang, country, variant) < 0) return null;
        String p = prefs.getString(PREF_VOICE, Voices.DEFAULT);
        return isEnglish(lang) ? voiceNameEn(p) : voiceName(p);
    }

    // ---- síntese ----

    @Override
    protected void onStop() {
        stopRequested = true;
    }

    @Override
    protected synchronized void onSynthesizeText(SynthesisRequest req, final SynthesisCallback cb) {
        try {
            synthesize(req, cb);
        } catch (Throwable e) {
            Log.e(TAG, "falha na síntese", e);
            cb.error(TextToSpeech.ERROR_SYNTHESIS);
        }
    }

    private void synthesize(SynthesisRequest req, final SynthesisCallback cb) {
        stopRequested = false;
        if (engine == null) {
            cb.error(TextToSpeech.ERROR_SERVICE);
            return;
        }
        if (onIsLanguageAvailable(req.getLanguage(), req.getCountry(), req.getVariant()) < 0) {
            cb.error(TextToSpeech.ERROR_INVALID_REQUEST);
            return;
        }
        // A voz escolhida no app vale sempre. O nome de voz que vem no pedido não
        // serve: o Android guarda a voz padrão que recebeu na primeira vez e
        // continua mandando esse nome mesmo depois de a escolha mudar no app.
        String profile = prefs.getString(PREF_VOICE, Voices.DEFAULT);
        if (!engine.setVoice(profile)) engine.setVoice(Voices.DEFAULT);
        // o idioma vem do pedido (TalkBack troca sozinho em textos marcados com o idioma)
        if (!engine.setLanguage(isEnglish(req.getLanguage()) ? "en" : "pt")) engine.setLanguage("pt");

        int rate = req.getSpeechRate() * prefs.getInt(PREF_RATE, 100) / 100;
        rate = Math.max(30, Math.min(rate, 800));
        int pitch = Math.max(25, Math.min(req.getPitch(), 400));
        engine.setParams(rate, pitch, prefs.getInt(PREF_INFLECTION, 100), 100);

        CharSequence cs = req.getCharSequenceText();
        String text = cs != null ? cs.toString() : req.getText();
        if (cb.start(engine.sampleRate(), AudioFormat.ENCODING_PCM_16BIT, 1) != TextToSpeech.SUCCESS) return;
        if (text == null || text.trim().isEmpty()) {
            cb.done();
            return;
        }
        final int max = cb.getMaxBufferSize();
        int r = engine.synth(text, new RoseEngine.AudioSink() {
            @Override
            public boolean write(byte[] buf, int len) {
                if (stopRequested) return true;
                for (int off = 0; off < len; off += max) {
                    int n = Math.min(max, len - off);
                    if (cb.audioAvailable(buf, off, n) != TextToSpeech.SUCCESS) return true;
                }
                return stopRequested;
            }
        });
        if (r < 0) cb.error(TextToSpeech.ERROR_SYNTHESIS);
        else if (r == 0 || !stopRequested) cb.done();
        // interrompido por onStop: o framework já descarta o pedido
    }
}
