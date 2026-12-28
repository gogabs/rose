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
    static final String PREF_LAST_ERROR = "last_error";
    private static final String LANG = "por", COUNTRY = "BRA";

    private RoseEngine engine;
    private volatile boolean stopRequested;
    private SharedPreferences prefs;

    @Override
    public void onCreate() {
        prefs = PreferenceManager.getDefaultSharedPreferences(this);
        try {
            engine = new RoseEngine(this, 4096);
            prefs.edit().remove(PREF_LAST_ERROR).apply();
        } catch (Throwable e) {   // UnsatisfiedLinkError não é Exception
            Log.e(TAG, "falha ao iniciar o motor", e);
            prefs.edit().putString(PREF_LAST_ERROR, "ao iniciar: " + e).apply();
        }
        super.onCreate();   // depois do motor: o super já pode consultar idiomas
    }

    @Override
    public void onDestroy() {
        super.onDestroy();
        if (engine != null) engine.close();
    }

    // ---- idiomas ----

    @Override
    protected int onIsLanguageAvailable(String lang, String country, String variant) {
        if (!LANG.equalsIgnoreCase(lang) && !"pt".equalsIgnoreCase(lang)) return TextToSpeech.LANG_NOT_SUPPORTED;
        if (COUNTRY.equalsIgnoreCase(country) || "BR".equalsIgnoreCase(country))
            return TextToSpeech.LANG_COUNTRY_AVAILABLE;
        return TextToSpeech.LANG_AVAILABLE;
    }

    @Override
    protected String[] onGetLanguage() {
        return new String[] { LANG, COUNTRY, "" };
    }

    @Override
    protected int onLoadLanguage(String lang, String country, String variant) {
        return onIsLanguageAvailable(lang, country, variant);
    }

    // ---- vozes (API 21+) ----

    static String voiceName(String profile) { return "pt-BR-x-rose-" + profile; }

    static String profileOf(String voiceName) {
        if (voiceName == null) return null;
        String p = voiceName.startsWith("pt-BR-x-rose-") ? voiceName.substring(13) : voiceName;
        return RoseEngine.voiceIndex(p) >= 0 ? p : null;
    }

    @Override
    public List<Voice> onGetVoices() {
        List<Voice> l = new ArrayList<>();
        Locale br = new Locale("pt", "BR");
        for (String v : RoseEngine.VOICES)
            l.add(new Voice(voiceName(v), br, Voice.QUALITY_NORMAL, Voice.LATENCY_VERY_LOW,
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
        return voiceName(prefs.getString(PREF_VOICE, RoseEngine.DEFAULT_VOICE));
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
            prefs.edit().putString(PREF_LAST_ERROR, "na síntese: " + e).apply();
            cb.error(TextToSpeech.ERROR_SYNTHESIS);
        }
    }

    private void synthesize(SynthesisRequest req, final SynthesisCallback cb) {
        stopRequested = false;
        if (engine == null) {
            if (!prefs.contains(PREF_LAST_ERROR)) prefs.edit().putString(PREF_LAST_ERROR, "motor não iniciado").apply();
            cb.error(TextToSpeech.ERROR_SERVICE);
            return;
        }
        if (onIsLanguageAvailable(req.getLanguage(), req.getCountry(), req.getVariant()) < 0) {
            prefs.edit().putString(PREF_LAST_ERROR, "idioma recusado: " + req.getLanguage() + "-" + req.getCountry()).apply();
            cb.error(TextToSpeech.ERROR_INVALID_REQUEST);
            return;
        }
        String profile = profileOf(req.getVoiceName());
        // pedido sem voz explícita (ou com a voz padrão do sistema): a escolhida no app
        if (profile == null || req.getVoiceName().equals(onGetDefaultVoiceNameFor(LANG, COUNTRY, "")))
            profile = prefs.getString(PREF_VOICE, RoseEngine.DEFAULT_VOICE);
        if (!engine.setVoice(profile)) engine.setVoice(RoseEngine.DEFAULT_VOICE);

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
        if (r < 0) {
            prefs.edit().putString(PREF_LAST_ERROR, "rose_synth devolveu " + r).apply();
            cb.error(TextToSpeech.ERROR_SYNTHESIS);
        }
        else if (r == 0 || !stopRequested) cb.done();
        // interrompido por onStop: o framework já descarta o pedido
    }
}
