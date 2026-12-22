package com.isas.plantmonitor;

import android.content.Context;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.speech.tts.Voice;
import android.util.Log;

import java.util.Locale;
import java.util.Set;

/**
 * Reads a sentence aloud with the phone's own text-to-speech (Android's WebView has none).
 * It prefers a voice stored on the phone, so it also works without internet.
 * Call every method on the main thread; the listener is called there too.
 */
final class Speaker {

    interface Listener {
        /** state: "start", "done" or "error" (code: noEngine, noVoice, muted, failed). */
        void onSpeech(String state, String code);
    }

    private static final String TAG = "PlantSpeech";
    private static final long START_TIMEOUT_MS = 10000;

    private final Context context;
    private final Listener listener;
    private final Handler main = new Handler(Looper.getMainLooper());

    private TextToSpeech tts;
    private boolean ready;
    private int generation;           // counts engine starts, so a late onInit of an old one is ignored
    private int serial;               // the current request; callbacks of older ones are ignored
    private String text, lang;        // waiting for the engine
    private boolean busy, retried;

    Speaker(Context context, Listener listener) {
        this.context = context.getApplicationContext();
        this.listener = listener;
    }

    /** Starts the engine early, so the first tap answers quickly. */
    void prepare() {
        if (tts != null) return;
        ready = false;
        final int g = ++generation;
        tts = new TextToSpeech(context, new TextToSpeech.OnInitListener() {
            @Override
            public void onInit(final int status) {
                main.post(new Runnable() {
                    @Override
                    public void run() {
                        if (g == generation) engineStarted(status);
                    }
                });
            }
        });
    }

    void speak(String newText, String newLang) {
        if (tts != null && ready) tts.stop();
        serial++;
        text = newText;
        lang = newLang;
        busy = true;
        retried = false;
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        if (am != null && am.getStreamVolume(AudioManager.STREAM_MUSIC) == 0) {
            finish("error", "muted");
            return;
        }
        main.removeCallbacks(startTimeout);
        main.postDelayed(startTimeout, START_TIMEOUT_MS);
        if (tts == null) prepare();
        else if (ready) say();
    }

    void stop() {
        serial++;
        if (tts != null && ready) tts.stop();
        if (busy) finish("done", null);
    }

    void shutdown() {
        main.removeCallbacks(startTimeout);
        busy = false;
        serial++;
        closeEngine();
    }

    private void closeEngine() {
        generation++;
        ready = false;
        if (tts != null) tts.shutdown();
        tts = null;
    }

    private final Runnable startTimeout = new Runnable() {
        @Override
        public void run() {
            if (!busy) return;
            Log.w(TAG, "no speech after " + START_TIMEOUT_MS + " ms");
            serial++;
            boolean engineUp = ready;
            closeEngine();
            finish("error", engineUp ? "failed" : "noEngine");
        }
    };

    private void engineStarted(int status) {
        if (status != TextToSpeech.SUCCESS) {
            Log.w(TAG, "engine init failed: " + status);
            closeEngine();                       // the next tap tries again
            if (busy) finish("error", "noEngine");
            return;
        }
        ready = true;
        tts.setOnUtteranceProgressListener(new UtteranceProgressListener() {
            @Override
            public void onStart(String id) {
                report(id, "start", null);
            }

            @Override
            public void onDone(String id) {
                report(id, "done", null);
            }

            @Override
            public void onError(String id) {
                report(id, "error", "failed");
            }

            @Override
            public void onError(String id, int code) {
                Log.w(TAG, "speech error " + code);
                report(id, "error", "failed");
            }

            @Override
            public void onStop(String id, boolean interrupted) {
                report(id, "done", null);        // another app took the engine
            }
        });
        if (busy) say();
    }

    private void say() {
        Locale locale = "en".equals(lang) ? Locale.US : Locale.JAPAN;
        int r = tts.setLanguage(locale);
        if (r == TextToSpeech.LANG_MISSING_DATA || r == TextToSpeech.LANG_NOT_SUPPORTED) {
            Log.w(TAG, "no voice for " + locale + ": " + r);
            closeEngine();                       // a voice installed later is then seen
            finish("error", "noVoice");
            return;
        }
        preferOfflineVoice(locale);
        if (tts.speak(text, TextToSpeech.QUEUE_FLUSH, new Bundle(), "s" + serial) == TextToSpeech.SUCCESS) return;
        closeEngine();
        if (retried) {
            finish("error", "failed");
        } else {                                 // the engine was updated or killed: start it again once
            retried = true;
            prepare();
        }
    }

    /** If the default voice needs the internet, use one that is stored on the phone. */
    private void preferOfflineVoice(Locale locale) {
        try {
            Voice now = tts.getVoice();
            if (now != null && !now.isNetworkConnectionRequired()) return;
            Set<Voice> all = tts.getVoices();
            if (all == null) return;
            Voice best = null;
            for (Voice v : all) {
                if (v.isNetworkConnectionRequired() || v.getLocale() == null) continue;
                if (!v.getLocale().getLanguage().equals(locale.getLanguage())) continue;
                if (v.getFeatures() != null && v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED)) continue;
                if (best == null || v.getQuality() > best.getQuality()) best = v;
            }
            if (best != null) tts.setVoice(best);
        } catch (RuntimeException e) {           // some engines have no voice list
            Log.w(TAG, "voice list", e);
        }
    }

    /** From the engine's own thread. */
    private void report(final String id, final String state, final String code) {
        main.post(new Runnable() {
            @Override
            public void run() {
                if (!busy || !("s" + serial).equals(id)) return;
                if ("start".equals(state)) {
                    main.removeCallbacks(startTimeout);
                    listener.onSpeech(state, null);
                } else {
                    finish(state, code);
                }
            }
        });
    }

    private void finish(String state, String code) {
        main.removeCallbacks(startTimeout);
        busy = false;
        listener.onSpeech(state, code);
    }
}
