package io.github.gogabs.rose;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;

/**
 * Tabela de vozes e registro de erros, sem nada de código nativo: a tela do app
 * tem que abrir mesmo que o motor não carregue.
 */
final class Voices {
    static final String[] NAMES = { "ambar", "jade", "onix", "quartzo" };
    static final String[] LABELS = { "Âmbar", "Jade", "Ônix", "Quartzo" };
    static final String DEFAULT = "ambar";

    private Voices() { }

    static int index(String name) {
        for (int i = 0; i < NAMES.length; i++) if (NAMES[i].equals(name)) return i;
        return -1;
    }

    // ---- erros: o último travamento e a falha do motor ficam num arquivo que a tela mostra ----

    static final String CRASH_FILE = "ultimo-erro.txt";
    static final String ENGINE_FILE = "erro-motor.txt";

    static String trace(Throwable e) {
        StringWriter w = new StringWriter();
        e.printStackTrace(new PrintWriter(w));
        return w.toString();
    }

    static void save(Context c, String file, String text) {
        try (FileOutputStream o = new FileOutputStream(new File(c.getFilesDir(), file))) {
            o.write(("Rose " + Updater.installedVersion(c) + ", Android " + android.os.Build.VERSION.RELEASE
                    + " (" + android.os.Build.MODEL + ")\n" + text).getBytes("UTF-8"));
        } catch (Exception ignored) { }
    }

    static String read(Context c, String file) {
        File f = new File(c.getFilesDir(), file);
        if (!f.exists()) return null;
        try (java.io.FileInputStream in = new java.io.FileInputStream(f)) {
            byte[] b = new byte[(int) Math.min(f.length(), 16384)];
            int n = in.read(b);
            return n > 0 ? new String(b, 0, n, "UTF-8") : null;
        } catch (Exception e) {
            return null;
        }
    }

    static void clear(Context c, String file) {
        //noinspection ResultOfMethodCallIgnored
        new File(c.getFilesDir(), file).delete();
    }

    /** Guarda o rastro de qualquer travamento antes de o Android fechar o app. */
    static synchronized void installCrashHandler(final Context ctx) {
        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        if (prev instanceof Handler) return;
        Thread.setDefaultUncaughtExceptionHandler(new Handler(ctx.getApplicationContext(), prev));
    }

    private static final class Handler implements Thread.UncaughtExceptionHandler {
        private final Context ctx;
        private final Thread.UncaughtExceptionHandler prev;
        Handler(Context c, Thread.UncaughtExceptionHandler p) { ctx = c; prev = p; }
        @Override
        public void uncaughtException(Thread t, Throwable e) {
            save(ctx, CRASH_FILE, trace(e));
            if (prev != null) prev.uncaughtException(t, e);
        }
    }
}