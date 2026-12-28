package io.github.gogabs.rose;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.AssetManager;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** Motor Rose: dados copiados dos assets para a pasta do app e a ponte JNI. */
public final class RoseEngine {
    static { System.loadLibrary("rose"); }

    /** Vozes: nome do perfil, nome exibido, feminina. */
    public static final String[] VOICES = { "ambar", "jade", "onix", "quartzo" };
    public static final String[] VOICE_LABELS = { "Âmbar", "Jade", "Ônix", "Quartzo" };
    public static final String DEFAULT_VOICE = "ambar";

    public interface AudioSink {
        /** Devolve true para interromper a fala. */
        boolean write(byte[] buf, int len);
    }

    private static native long nativeNew(String dataDir) throws IOException;
    private static native void nativeFree(long h);
    private static native boolean nativeSetVoice(long h, String name);
    private static native boolean nativeSetLanguage(long h, String lang);
    private static native void nativeSetParams(long h, int rate, int pitch, int infl, int vol);
    private static native int nativeSampleRate(long h);
    private native int nativeSynth(long h, String text, byte[] buf);

    private long handle;
    private String voice = "", lang = "";
    private final byte[] buf;
    private AudioSink sink;

    public RoseEngine(Context ctx, int bufBytes) throws IOException {
        File dir = ensureData(ctx);
        handle = nativeNew(dir.getAbsolutePath());
        buf = new byte[Math.max(512, bufBytes & ~1)];
    }

    public synchronized void close() {
        if (handle != 0) nativeFree(handle);
        handle = 0;
    }

    public int sampleRate() { return nativeSampleRate(handle); }

    public boolean setVoice(String name) {
        if (name.equals(voice)) return true;
        if (!nativeSetVoice(handle, name)) return false;
        voice = name;
        return true;
    }

    /** "pt" ou "en". Devolve false se o idioma não está nos dados. */
    public boolean setLanguage(String l) {
        if (l.equals(lang)) return true;
        if (!nativeSetLanguage(handle, l)) return false;
        lang = l;
        return true;
    }

    /** Todos em %, 100 = normal. */
    public void setParams(int rate, int pitch, int inflection, int volume) {
        nativeSetParams(handle, rate, pitch, inflection, volume);
    }

    /** 0 = terminou, 1 = interrompido, < 0 = erro. */
    public int synth(String text, AudioSink s) {
        sink = s;
        try {
            return nativeSynth(handle, text, buf);
        } finally {
            sink = null;
        }
    }

    /** Chamado pelo código nativo com buf[0..len). */
    @SuppressWarnings("unused")
    private boolean onAudio(int len) {
        return sink == null || sink.write(buf, len);
    }

    public static int voiceIndex(String name) {
        for (int i = 0; i < VOICES.length; i++) if (VOICES[i].equals(name)) return i;
        return -1;
    }

    // ---- dados ----

    /** Copia assets/data para files/data quando o app é instalado ou atualizado. */
    static synchronized File ensureData(Context ctx) throws IOException {
        File root = new File(ctx.getFilesDir(), "data");
        File dir = new File(root, "pt-BR");
        SharedPreferences p = ctx.getSharedPreferences("rose_data", Context.MODE_PRIVATE);
        long ver;
        try {
            ver = ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0).lastUpdateTime;
        } catch (Exception e) {
            ver = 0;
        }
        if (p.getLong("copied", -1) == ver && new File(dir, "phonemes.txt").exists()) return dir;
        deleteTree(root);
        copyAssets(ctx.getAssets(), "data", root);
        p.edit().putLong("copied", ver).apply();
        return dir;
    }

    private static void copyAssets(AssetManager am, String path, File dst) throws IOException {
        String[] list = am.list(path);
        if (list != null && list.length > 0) {
            if (!dst.isDirectory() && !dst.mkdirs()) throw new IOException("mkdir " + dst);
            for (String n : list) copyAssets(am, path + "/" + n, new File(dst, n));
            return;
        }
        try (InputStream in = am.open(path); OutputStream out = new FileOutputStream(dst)) {
            byte[] b = new byte[16384];
            int r;
            while ((r = in.read(b)) > 0) out.write(b, 0, r);
        }
    }

    private static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }
}
