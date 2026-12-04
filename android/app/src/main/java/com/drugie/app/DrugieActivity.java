package com.drugie.app;

import org.libsdl.app.SDLActivity;

/** Thin Android shell: SDL owns the window, all app logic is native C++ (libmain.so). */
public class DrugieActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "SDL3_ttf", "main"};
    }
}
