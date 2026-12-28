package io.github.gogabs.rose;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;

/** Frase de exemplo que o Android fala no botão "Ouvir exemplo". */
public class SampleTextActivity extends Activity {
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        Intent r = new Intent();
        r.putExtra("sampleText", getString(R.string.sample));
        setResult(TextToSpeech.LANG_AVAILABLE, r);
        finish();
    }
}
