// Euclid's activity: JUCE's, plus a foreground service for as long as the app is open, so Android keeps the
// sound going with the screen off or another app in front (a gig, not a battery saver).
package studio.cu.euclid;

import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.net.wifi.WifiManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Rect;
import android.media.AudioAttributes;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.window.SplashScreen;
import android.window.SplashScreenView;

import java.util.Collections;

// as com.rmsl.juce.JuceActivity (JUCE registers these natives on the app's activity class)
public class EuclidActivity extends Activity
{
    private native void appNewIntent (Intent intent);
    private native void appOnResume();

    @Override
    protected void onNewIntent (Intent intent)
    {
        super.onNewIntent (intent);
        setIntent (intent);
        appNewIntent (intent);
    }

    @Override
    protected void onResume()
    {
        super.onResume();
        appOnResume();
    }

    // ----- for the keys (Phone.cpp) -----
    // nobody can see it: another app over all of it, or the display is dark. (Paused isn't that: beside another app it's still to be seen)
    private native void seen (boolean yes);
    @Override
    protected void onStart()   { super.onStart(); seen (true); }
    @Override
    protected void onStop()    { super.onStop(); seen (false); }

    private native void touchCancelled (int pointer);

    // JUCE's screen is a window of its own, not a part of this activity's: its view is where the touches come. One the
    // system takes away (Back, Home, a palm) reaches JUCE as a finger lifted, so the keys are told first
    public void watchTouches (View v)
    {
        v.setOnTouchListener (new View.OnTouchListener()
        {
            @Override
            public boolean onTouch (View view, MotionEvent e)
            {
                final int a = e.getActionMasked();
                final boolean lift = a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_POINTER_UP;

                if (a == MotionEvent.ACTION_CANCEL)
                    touchCancelled (-1);
                else if (lift && (e.getFlags() & 0x20) != 0)   // FLAG_CANCELED (Android 13)
                    touchCancelled (e.getPointerId (e.getActionIndex()));

                return false;   // and on to JUCE
            }
        });
    }

    // ----- the phone's sound (App::askSound) -----
    private native void soundTaken (int how);
    private AudioFocusRequest sound;

    // asks for it as music, at PLAY. From then on Android tells Euclid of calls, alarms and other apps' music, and mutes it for a call by
    // itself (12 and later, only for an app that has asked). false: refused, and Euclid plays anyway
    public boolean takeSound()
    {
        try
        {
            if (sound == null)
                sound = new AudioFocusRequest.Builder (AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes (new AudioAttributes.Builder().setUsage (AudioAttributes.USAGE_MEDIA)
                                                                      .setContentType (AudioAttributes.CONTENT_TYPE_MUSIC).build())
                    .setWillPauseWhenDucked (true)   // (Android turns nothing down for a message: it tells us, and we play on)
                    .setOnAudioFocusChangeListener (new AudioManager.OnAudioFocusChangeListener()
                    {
                        @Override
                        public void onAudioFocusChange (int change)
                        {
                            if (change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) soundTaken (0);
                            else if (change == AudioManager.AUDIOFOCUS_LOSS)      soundTaken (1);
                            else if (change == AudioManager.AUDIOFOCUS_GAIN)      soundTaken (2);
                            // AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK, a short sound: nothing. On a stage it must never dip
                        }
                    }, new Handler (Looper.getMainLooper()))
                    .build();
            return ((AudioManager) getSystemService (AUDIO_SERVICE)).requestAudioFocus (sound) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
        }
        catch (Exception e) { return false; }
    }

    public void giveSound()
    {
        try { if (sound != null) ((AudioManager) getSystemService (AUDIO_SERVICE)).abandonAudioFocusRequest (sound); }
        catch (Exception e) {}
    }

    // ----- where the sound goes (phone::ways) -----
    private native void waysChanged();
    private AudioDeviceCallback waysSeen;

    // every way out Android knows of now, a line each: its number, its kind and its name
    public String ways()
    {
        final StringBuilder all = new StringBuilder();
        try
        {
            for (AudioDeviceInfo d : ((AudioManager) getSystemService (AUDIO_SERVICE)).getDevices (AudioManager.GET_DEVICES_OUTPUTS))
                all.append (d.getId()).append ('\t').append (d.getType()).append ('\t')
                   .append (d.getProductName() == null ? "" : d.getProductName().toString().replace ('\t', ' ').replace ('\n', ' ')).append ('\n');
        }
        catch (Exception e) {}
        return all.toString();
    }

    private void watchWays()
    {
        waysSeen = new AudioDeviceCallback()
        {
            @Override
            public void onAudioDevicesAdded (AudioDeviceInfo[] d)   { waysChanged(); }
            @Override
            public void onAudioDevicesRemoved (AudioDeviceInfo[] d) { waysChanged(); }
        };
        try { ((AudioManager) getSystemService (AUDIO_SERVICE)).registerAudioDeviceCallback (waysSeen, new Handler (Looper.getMainLooper())); }
        catch (Exception e) {}
    }

    // how often this window is shown a second (0: as Android likes). JUCE makes new settings when the window changes size: asked again then
    public void steady (View v, float hz)
    {
        if (! (v.getLayoutParams() instanceof WindowManager.LayoutParams)) return;
        final WindowManager.LayoutParams p = (WindowManager.LayoutParams) v.getLayoutParams();
        if (p.preferredRefreshRate == hz) return;
        p.preferredRefreshRate = hz;
        getWindowManager().updateViewLayout (v, p);
    }

    // Android's own start screen (12 and later) goes at once, without its animation: that one dims the mark and slides the
    // window, and the opening (ui/Opening.h) goes on from the very same picture. It waits for this
    private boolean startGone = Build.VERSION.SDK_INT < 31;

    public boolean startGone()
    {
        return startGone;
    }

    private void endStartScreen()
    {
        if (Build.VERSION.SDK_INT < 31) return;
        getSplashScreen().setOnExitAnimationListener (new SplashScreen.OnExitAnimationListener()
        {
            @Override
            public void onSplashScreenExit (SplashScreenView v)
            {
                v.remove();
                startGone = true;
            }
        });
    }

    // false: "Remove animations" (or an animator scale of 0) is on in Android's settings
    public boolean animations()
    {
        return Settings.Global.getFloat (getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE, 1f) > 0;
    }

    // Back, with nothing open: out of Euclid as Home does, never closing it (PlaybackService keeps the sound going)
    public void leave()
    {
        moveTaskToBack (true);
    }

    // a page of the web, in the phone's own browser (false: there isn't one, or it isn't allowed)
    public boolean openPage (String address)
    {
        try
        {
            startActivity (new Intent (Intent.ACTION_VIEW, android.net.Uri.parse (address)));
            return true;
        }
        catch (RuntimeException e) { return false; }
    }

    // a light tick (off when the phone's touch feedback is off)
    public void touchTick()
    {
        getWindow().getDecorView().performHapticFeedback (HapticFeedbackConstants.CLOCK_TICK);
    }

    // drags that start here (in JUCE's view) are the app's, not Back's (Android allows 200 dp of each edge, counted from the foot)
    public void keepBackOff (View v, int left, int top, int right, int bottom)
    {
        if (Build.VERSION.SDK_INT < 29) return;
        final Rect r = new Rect (left, top, right, bottom);
        v.setSystemGestureExclusionRects (r.isEmpty() ? Collections.<Rect>emptyList() : Collections.singletonList (r));
    }

    // the middle of the camera in the screen, in pixels: x in the high half, y in the low one. -1: none, more than one, or not told
    public long hole()
    {
        if (Build.VERSION.SDK_INT < 28) return -1;
        final WindowInsets w = getWindow().getDecorView().getRootWindowInsets();
        if (w == null || w.getDisplayCutout() == null || w.getDisplayCutout().getBoundingRects().size() != 1) return -1;
        final Rect r = w.getDisplayCutout().getBoundingRects().get (0);
        return ((long) r.centerX() << 32) | r.centerY();
    }

    // how much of the foot of the screen a swipe home starts in, in pixels (nobody can have that part)
    public int homeSwipe()
    {
        if (Build.VERSION.SDK_INT < 29) return 0;
        final WindowInsets w = getWindow().getDecorView().getRootWindowInsets();
        if (w == null) return 0;
        if (Build.VERSION.SDK_INT >= 30) return w.getInsetsIgnoringVisibility (WindowInsets.Type.mandatorySystemGestures()).bottom;
        return w.getMandatorySystemGestureInsets().bottom;
    }

    private WifiManager.MulticastLock multicast;

    @Override
    protected void onCreate (Bundle state)
    {
        super.onCreate (state);
        endStartScreen();
        watchWays();
        if (checkSelfPermission ("android.permission.CHANGE_WIFI_MULTICAST_STATE") == PackageManager.PERMISSION_GRANTED) try
        {   // syncing over Wi-Fi finds the others by multicast, which many phones filter out without this (the store version doesn't ask for it)
            WifiManager wifi = (WifiManager) getApplicationContext().getSystemService (Context.WIFI_SERVICE);
            multicast = wifi.createMulticastLock ("euclid");
            multicast.setReferenceCounted (false);
            multicast.acquire();
        }
        catch (Exception e) {}
        try
        {
            startPlayback();
        }
        catch (Exception e) {}
    }

    private void startPlayback()
    {
        Intent i = new Intent (this, PlaybackService.class);
        if (Build.VERSION.SDK_INT >= 26) startForegroundService (i); else startService (i);
    }

    // may Euclid show its notification? Asked at the first PLAY and never again: without it the sound goes on just the same
    public void askNotice()
    {
        if (Build.VERSION.SDK_INT < 33 || checkSelfPermission (NOTICE) == PackageManager.PERMISSION_GRANTED) return;
        final SharedPreferences p = getSharedPreferences ("euclid", MODE_PRIVATE);
        if (p.getBoolean ("askedNotice", false)) return;
        p.edit().putBoolean ("askedNotice", true).apply();
        requestPermissions (new String[] { NOTICE }, 7);
    }

    private static final String NOTICE = "android.permission.POST_NOTIFICATIONS";

    @Override
    public void onRequestPermissionsResult (int code, String[] names, int[] answers)
    {
        super.onRequestPermissionsResult (code, names, answers);
        if (code == 7 && answers.length > 0 && answers[0] == PackageManager.PERMISSION_GRANTED)
            try { startPlayback(); } catch (Exception e) {}   // (its notification was held back until now)
    }

    @Override
    protected void onDestroy()
    {
        try { if (waysSeen != null) ((AudioManager) getSystemService (AUDIO_SERVICE)).unregisterAudioDeviceCallback (waysSeen); } catch (Exception e) {}
        try { stopService (new Intent (this, PlaybackService.class)); } catch (Exception e) {}
        try { if (multicast != null) multicast.release(); } catch (Exception e) {}
        super.onDestroy();
    }
}
