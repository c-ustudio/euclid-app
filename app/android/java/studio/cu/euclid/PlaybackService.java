// Keeps Euclid in the foreground as far as Android is concerned: a quiet notification while the app is open.
package studio.cu.euclid;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

public class PlaybackService extends Service
{
    private static final String CHANNEL = "euclid_playback";

    @Override
    public int onStartCommand (Intent intent, int flags, int startId)
    {
        NotificationManager nm = (NotificationManager) getSystemService (NOTIFICATION_SERVICE);
        Notification.Builder b;

        if (Build.VERSION.SDK_INT >= 26)
        {
            NotificationChannel ch = new NotificationChannel (CHANNEL, "Playback", NotificationManager.IMPORTANCE_LOW);
            ch.setDescription ("Keeps Euclid playing with the screen off");
            nm.createNotificationChannel (ch);
            b = new Notification.Builder (this, CHANNEL);
        }
        else
        {
            b = new Notification.Builder (this);
        }

        Intent open = new Intent (this, EuclidActivity.class);
        open.setFlags (Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
        PendingIntent pi = PendingIntent.getActivity (this, 0, open, PendingIntent.FLAG_IMMUTABLE);

        Notification n = b.setContentTitle ("Euclid")
                          .setContentText ("Ready to play, also with the screen off")
                          .setSmallIcon (R.drawable.ic_note)
                          .setContentIntent (pi)
                          .setOngoing (true)
                          .build();

        try
        {
            if (Build.VERSION.SDK_INT >= 29)
                startForeground (1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else
                startForeground (1, n);
        }
        catch (Exception e) { stopSelf(); }   // couldn't go to the foreground: don't linger (Android would close the app)

        return START_NOT_STICKY;   // never come back on its own without Euclid behind it
    }

    @Override
    public IBinder onBind (Intent intent) { return null; }
}
