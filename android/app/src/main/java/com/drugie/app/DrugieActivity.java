package com.drugie.app;

import android.Manifest;
import android.app.Activity;
import android.content.ContentUris;
import android.content.Context;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.CalendarContract;
import android.view.DisplayCutout;
import android.view.KeyEvent;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.util.Calendar;
import java.util.TimeZone;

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
        // Fullscreen also beside the front camera: the app keeps clear of it itself.
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }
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

    /**
     * Instances of the phone's visible calendars overlapping [from, to) (Unix ms),
     * one per line: begin, end, allDay (0/1), colour (ARGB), calendar, title,
     * separated by tabs. All-day instances are moved to local midnights. Null
     * without the READ_CALENDAR permission. Called from native code (SdlCalendar).
     */
    public static String queryCalendar(long from, long to) {
        Context ctx = SDLActivity.getContext();
        if (ctx == null) return "";
        if (Build.VERSION.SDK_INT >= 23
                && ctx.checkSelfPermission(Manifest.permission.READ_CALENDAR) != PackageManager.PERMISSION_GRANTED) {
            return null;
        }
        Uri.Builder uri = CalendarContract.Instances.CONTENT_URI.buildUpon();
        ContentUris.appendId(uri, from);
        ContentUris.appendId(uri, to);
        String[] columns = {
            CalendarContract.Instances.BEGIN, CalendarContract.Instances.END, CalendarContract.Instances.ALL_DAY,
            CalendarContract.Instances.DISPLAY_COLOR, CalendarContract.Instances.CALENDAR_DISPLAY_NAME,
            CalendarContract.Instances.TITLE,
        };
        StringBuilder out = new StringBuilder();
        try (Cursor c = ctx.getContentResolver().query(uri.build(), columns,
                CalendarContract.Instances.VISIBLE + "=1", null, CalendarContract.Instances.BEGIN)) {
            if (c == null) return "";
            while (c.moveToNext()) {
                long begin = c.getLong(0), end = c.getLong(1);
                boolean allDay = c.getInt(2) != 0;
                if (allDay) {  // stored as UTC midnights
                    begin = localMidnight(begin);
                    end = localMidnight(end);
                }
                out.append(begin).append('\t').append(end).append('\t').append(allDay ? '1' : '0').append('\t')
                   .append(c.getInt(3) & 0xFFFFFFFFL).append('\t').append(clean(c.getString(4))).append('\t')
                   .append(clean(c.getString(5))).append('\n');
            }
        } catch (RuntimeException e) {
            return "";
        }
        return out.toString();
    }

    /**
     * The display cutout's areas in window pixels, "left top right bottom" each,
     * separated by ';'; empty without one. Called from native code (SdlPlatform).
     */
    public static String displayCutout() {
        if (Build.VERSION.SDK_INT < 28) return "";
        Context ctx = SDLActivity.getContext();
        if (!(ctx instanceof Activity)) return "";
        WindowInsets insets = ((Activity) ctx).getWindow().getDecorView().getRootWindowInsets();
        DisplayCutout cutout = insets == null ? null : insets.getDisplayCutout();
        if (cutout == null) return "";
        StringBuilder out = new StringBuilder();
        for (Rect r : cutout.getBoundingRects()) {
            out.append(r.left).append(' ').append(r.top).append(' ').append(r.right).append(' ').append(r.bottom).append(';');
        }
        return out.toString();
    }

    private static long localMidnight(long utcMidnight) {
        Calendar utc = Calendar.getInstance(TimeZone.getTimeZone("UTC"));
        utc.setTimeInMillis(utcMidnight);
        Calendar local = Calendar.getInstance();
        local.clear();
        local.set(utc.get(Calendar.YEAR), utc.get(Calendar.MONTH), utc.get(Calendar.DAY_OF_MONTH));
        return local.getTimeInMillis();
    }

    private static String clean(String s) {
        return s == null ? "" : s.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ');
    }
}
