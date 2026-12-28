package io.github.gogabs.rose;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.preference.PreferenceManager;
import android.speech.tts.TextToSpeech;
import android.text.InputType;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.Locale;

/**
 * Tela do app (e "configurações do mecanismo" no Android): voz, ajuste de
 * velocidade e entonação, e um campo para ouvir. Feita só com componentes
 * padrão para funcionar bem com o TalkBack.
 */
public class SettingsActivity extends Activity {
    private SharedPreferences prefs;
    private TextToSpeech tts;
    private boolean ttsReady;
    private EditText text;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = PreferenceManager.getDefaultSharedPreferences(this);
        setTitle(R.string.app_name);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);

        heading(root, R.string.voice);
        RadioGroup voices = new RadioGroup(this);
        String cur = prefs.getString(RoseTtsService.PREF_VOICE, RoseEngine.DEFAULT_VOICE);
        for (int i = 0; i < RoseEngine.VOICES.length; i++) {
            RadioButton rb = new RadioButton(this);
            rb.setText(RoseEngine.VOICE_LABELS[i]);
            rb.setId(1000 + i);
            voices.addView(rb);
            if (RoseEngine.VOICES[i].equals(cur)) rb.setChecked(true);
        }
        voices.setOnCheckedChangeListener(new RadioGroup.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(RadioGroup g, int id) {
                int i = id - 1000;
                if (i >= 0 && i < RoseEngine.VOICES.length)
                    prefs.edit().putString(RoseTtsService.PREF_VOICE, RoseEngine.VOICES[i]).apply();
            }
        });
        root.addView(voices);

        slider(root, R.string.rate, RoseTtsService.PREF_RATE, 50, 300);
        slider(root, R.string.inflection, RoseTtsService.PREF_INFLECTION, 0, 200);

        heading(root, R.string.test);
        text = new EditText(this);
        text.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
        text.setText(R.string.sample);
        text.setContentDescription(getString(R.string.test));
        root.addView(text);

        Button speak = new Button(this);
        speak.setText(R.string.speak);
        speak.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) { speak(); }
        });
        root.addView(speak);

        Button sys = new Button(this);
        sys.setText(R.string.system_settings);
        sys.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                try {
                    startActivity(new Intent("com.android.settings.TTS_SETTINGS"));
                } catch (Exception e) {
                    startActivity(new Intent(android.provider.Settings.ACTION_SETTINGS));
                }
            }
        });
        root.addView(sys);

        TextView about = new TextView(this);
        about.setText(R.string.about);
        about.setPadding(0, pad, 0, 0);
        root.addView(about);

        ScrollView sv = new ScrollView(this);
        sv.addView(root);
        setContentView(sv);

        tts = new TextToSpeech(this, new TextToSpeech.OnInitListener() {
            @Override
            public void onInit(int status) {
                ttsReady = status == TextToSpeech.SUCCESS;
                if (ttsReady) tts.setLanguage(new Locale("pt", "BR"));
            }
        }, getPackageName());
    }

    private void heading(LinearLayout root, int res) {
        TextView t = new TextView(this);
        t.setText(res);
        t.setTextSize(20);
        t.setPadding(0, (int) (12 * getResources().getDisplayMetrics().density), 0, 0);
        if (android.os.Build.VERSION.SDK_INT >= 28) t.setAccessibilityHeading(true);
        root.addView(t);
    }

    /** Barra de 0..(max-min), guardando min+progresso em %. */
    private void slider(LinearLayout root, final int label, final String key, final int min, int max) {
        heading(root, label);
        final TextView val = new TextView(this);
        final SeekBar sb = new SeekBar(this);
        sb.setMax((max - min) / 5);
        int v = prefs.getInt(key, 100);
        sb.setProgress((v - min) / 5);
        val.setText(v + "%");
        describe(sb, v);
        sb.setContentDescription(getString(label));
        sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar s, int p, boolean user) {
                int pct = min + p * 5;
                val.setText(pct + "%");
                describe(sb, pct);
                prefs.edit().putInt(key, pct).apply();
            }
            @Override public void onStartTrackingTouch(SeekBar s) { }
            @Override public void onStopTrackingTouch(SeekBar s) { }
        });
        root.addView(sb);
        root.addView(val);
    }

    /* o TalkBack anunciaria a posição da barra; anuncia o valor de verdade */
    private static void describe(SeekBar sb, int pct) {
        if (android.os.Build.VERSION.SDK_INT >= 30) sb.setStateDescription(pct + "%");
    }

    private void speak() {
        if (!ttsReady) return;
        tts.speak(text.getText().toString(), TextToSpeech.QUEUE_FLUSH, null, "teste");
    }

    @Override
    protected void onDestroy() {
        if (tts != null) tts.shutdown();
        super.onDestroy();
    }
}
