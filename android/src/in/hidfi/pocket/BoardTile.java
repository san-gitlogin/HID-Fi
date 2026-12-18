package in.hidfi.pocket;

import android.app.PendingIntent;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;

import java.util.List;

/** Quick Settings tile: one board opens its dashboard; several (or none) open the app to choose. */
public class BoardTile extends TileService {
    @Override public void onStartListening() {
        Tile t = getQsTile();
        if (t == null) return;
        List<Boards.Board> b = Boards.load(this);
        t.setLabel(b.size() == 1 ? b.get(0).label : "HID-Fi");
        t.setState(b.isEmpty() ? Tile.STATE_INACTIVE : Tile.STATE_ACTIVE);
        t.updateTile();
    }

    @Override public void onClick() {
        List<Boards.Board> b = Boards.load(this);
        Intent i = b.size() == 1 ? new Intent(Intent.ACTION_VIEW, Uri.parse(b.get(0).url()))
                : new Intent(this, MainActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        if (Build.VERSION.SDK_INT >= 34) {
            // Android 14 refuses the Intent form for apps that target it.
            startActivityAndCollapse(PendingIntent.getActivity(this, 0, i, PendingIntent.FLAG_IMMUTABLE));
        } else {
            startActivityAndCollapseCompat(i);
        }
    }

    @SuppressWarnings("deprecation")
    private void startActivityAndCollapseCompat(Intent i) {
        startActivityAndCollapse(i);
    }
}
