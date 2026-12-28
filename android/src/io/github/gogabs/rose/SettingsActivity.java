package io.github.gogabs.rose;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;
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
 * velocidade e entonação, um campo para ouvir e as atualizações. Feita só com
 * componentes padrão para funcionar bem com o TalkBack.
 */
public class SettingsActivity extends Activity {
    static final String EXTRA_INSTALL_UPDATE = "install_update";

    private SharedPreferences prefs;
    private TextToSpeech tts;
    private boolean ttsReady;
    private EditText text;
    private TextView updStatus;
    private Button updButton;
    private Updater.Release pending;
    private boolean installWhenFound;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        Voices.installCrashHandler(this);
        prefs = PreferenceManager.getDefaultSharedPreferences(this);
        setTitle(R.string.app_name);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);

        heading(root, R.string.voice);
        RadioGroup voices = new RadioGroup(this);
        String cur = prefs.getString(RoseTtsService.PREF_VOICE, Voices.DEFAULT);
        for (int i = 0; i < Voices.NAMES.length; i++) {
            RadioButton rb = new RadioButton(this);
            rb.setText(Voices.LABELS[i]);
            rb.setId(1000 + i);
            voices.addView(rb);
            if (Voices.NAMES[i].equals(cur)) rb.setChecked(true);
        }
        voices.setOnCheckedChangeListener(new RadioGroup.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(RadioGroup g, int id) {
                int i = id - 1000;
                if (i >= 0 && i < Voices.NAMES.length)
                    prefs.edit().putString(RoseTtsService.PREF_VOICE, Voices.NAMES[i]).apply();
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
            public void onClick(View v) {
                if (ttsReady) tts.speak(text.getText().toString(), TextToSpeech.QUEUE_FLUSH, null, "teste");
            }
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

        heading(root, R.string.updates);
        updStatus = new TextView(this);
        if (Build.VERSION.SDK_INT >= 19) updStatus.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        updStatus.setText(getString(R.string.update_version, Updater.installedVersion(this)));
        root.addView(updStatus);
        updButton = new Button(this);
        updButton.setText(R.string.update_check);
        updButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (pending != null) install(pending);
                else check(true);
            }
        });
        root.addView(updButton);

        problems(root);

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

        // nada do que vem abaixo pode impedir a tela de abrir
        try {
            UpdateJob.schedule(this);
        } catch (Throwable e) {
            Voices.save(this, Voices.CRASH_FILE, Voices.trace(e));
        }
        try {
            if (Build.VERSION.SDK_INT >= 33 &&
                    checkSelfPermission("android.permission.POST_NOTIFICATIONS") != android.content.pm.PackageManager.PERMISSION_GRANTED)
                requestPermissions(new String[] { "android.permission.POST_NOTIFICATIONS" }, 1);
        } catch (Throwable ignored) { }
        installWhenFound = getIntent().getBooleanExtra(EXTRA_INSTALL_UPDATE, false);
        check(false);
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        if (i.getBooleanExtra(EXTRA_INSTALL_UPDATE, false)) {
            if (pending != null) install(pending);
            else { installWhenFound = true; check(true); }
        }
    }

    // ---- atualizações ----

    private void check(final boolean interactive) {
        if (interactive) updStatus.setText(R.string.update_checking);
        Updater.checkAsync(this, new Updater.CheckListener() {
            @Override
            public void onResult(Updater.Release r, Exception err) {
                if (isFinishing()) return;
                if (err != null) {
                    if (interactive) updStatus.setText(getString(R.string.update_error, err.getMessage()));
                    return;
                }
                if (r == null) {
                    pending = null;
                    if (interactive) updStatus.setText(getString(R.string.update_latest, Updater.installedVersion(SettingsActivity.this)));
                    return;
                }
                pending = r;
                updStatus.setText(getString(R.string.update_available, r.version));
                updButton.setText(getString(R.string.update_install, r.version));
                if (installWhenFound) { installWhenFound = false; install(r); }
            }
        });
    }

    private void install(Updater.Release r) {
        if (!Updater.canInstall(this)) {
            updStatus.setText(R.string.update_allow);
            Updater.openInstallPermission(this);
            return;
        }
        updButton.setEnabled(false);
        updStatus.setText(getString(R.string.update_downloading, r.version));
        Updater.downloadAndInstallAsync(this, r, new Updater.InstallListener() {
            @Override
            public void onDone(Exception err) {
                updButton.setEnabled(true);
                updStatus.setText(err == null ? getString(R.string.update_confirm)
                                              : getString(R.string.update_error, err.getMessage()));
            }
        });
    }

    /** Mostra a falha do motor e o último travamento, se houver, para copiar e mandar. */
    private void problems(LinearLayout root) {
        final String eng = Voices.read(this, Voices.ENGINE_FILE), crash = Voices.read(this, Voices.CRASH_FILE);
        if (eng == null && crash == null) return;
        heading(root, R.string.problems);
        final TextView t = new TextView(this);
        StringBuilder sb = new StringBuilder();
        if (eng != null) sb.append(getString(R.string.engine_failed)).append("\n").append(eng).append("\n");
        if (crash != null) sb.append(getString(R.string.last_crash)).append("\n").append(crash);
        t.setText(sb.toString().trim());
        t.setTextIsSelectable(true);
        root.addView(t);
        Button copy = new Button(this);
        copy.setText(R.string.copy_error);
        copy.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                android.content.ClipboardManager cm = (android.content.ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
                if (cm != null) cm.setPrimaryClip(android.content.ClipData.newPlainText("Rose", t.getText()));
                v.announceForAccessibility(getString(R.string.copied));
            }
        });
        root.addView(copy);
        if (crash != null) {
            Button clear = new Button(this);
            clear.setText(R.string.clear_error);
            clear.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    Voices.clear(SettingsActivity.this, Voices.CRASH_FILE);
                    v.announceForAccessibility(getString(R.string.cleared));
                    v.setEnabled(false);
                }
            });
            root.addView(clear);
        }
    }

    // ---- componentes ----

    private void heading(LinearLayout root, int res) {
        TextView t = new TextView(this);
        t.setText(res);
        t.setTextSize(20);
        t.setPadding(0, (int) (12 * getResources().getDisplayMetrics().density), 0, 0);
        if (Build.VERSION.SDK_INT >= 28) t.setAccessibilityHeading(true);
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
        if (Build.VERSION.SDK_INT >= 30) sb.setStateDescription(pct + "%");
    }

    @Override
    protected void onDestroy() {
        if (tts != null) tts.shutdown();
        super.onDestroy();
    }
}
