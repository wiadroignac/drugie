package com.drugie.app;

import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import org.libsdl.app.SDLActivity;

/** Thin Android shell: SDL owns the window, all app logic is native C++ (libmain.so). */
public class DrugieActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "SDL3_ttf", "main"};
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // With predictive back (Android 16 and target SDK 36) the system back
        // gesture no longer arrives as a key and would close the activity.
        // Hand it to the app as the back key: it goes back like the arrow in
        // the top-left corner (and leaves only from the start screen).
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, new OnBackInvokedCallback() {
                        @Override
                        public void onBackInvoked() {
                            SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_BACK);
                            SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_BACK);
                        }
                    });
        }
    }
}
