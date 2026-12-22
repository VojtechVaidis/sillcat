package app.sillcat;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.View;
import android.widget.RemoteViews;

public class WidgetProvider extends AppWidgetProvider {
    @Override
    public void onUpdate(Context context, AppWidgetManager manager, int[] ids) {
        RefreshJob.schedule(context, 0);
    }

    @Override
    public void onAppWidgetOptionsChanged(Context context, AppWidgetManager manager, int id, Bundle options) {
        RefreshJob.schedule(context, 0);
    }

    static int[] ids(Context context) {
        return AppWidgetManager.getInstance(context).getAppWidgetIds(new ComponentName(context, WidgetProvider.class));
    }

    /** clockColor is empty when a message covers the window, so there is no clock. */
    static void show(Context context, Bitmap picture, String clockColor, String note) {
        AppWidgetManager manager = AppWidgetManager.getInstance(context);
        for (int id : ids(context)) {
            Bundle options = manager.getAppWidgetOptions(id);
            // In portrait the widget is as wide as the minimum and as tall as the maximum.
            int width = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH);
            int height = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT);
            float side = width > 0 && height > 0 ? Math.min(width, height) : 110;
            float pixel = side / 240;  // one pixel of the display in dp

            RemoteViews views = base(context);
            views.setViewLayoutWidth(android.R.id.background, side, TypedValue.COMPLEX_UNIT_DIP);
            views.setViewLayoutHeight(android.R.id.background, side, TypedValue.COMPLEX_UNIT_DIP);
            views.setImageViewBitmap(R.id.picture, picture);
            boolean clock = !clockColor.isEmpty();
            views.setViewVisibility(R.id.clock, clock ? View.VISIBLE : View.GONE);
            if (clock) {
                views.setTextColor(R.id.clock, Color.parseColor(clockColor));
                views.setTextViewTextSize(R.id.clock, TypedValue.COMPLEX_UNIT_DIP, 62 * pixel);
                views.setViewLayoutMargin(R.id.clock, RemoteViews.MARGIN_TOP, 9 * pixel, TypedValue.COMPLEX_UNIT_DIP);
            }
            setNote(views, note);
            manager.updateAppWidget(id, views);
        }
    }

    /** Keeps the last picture and says that it may be old. */
    static void showNoConnection(Context context) {
        RemoteViews views = base(context);
        setNote(views, context.getString(R.string.no_connection));
        AppWidgetManager.getInstance(context).partiallyUpdateAppWidget(ids(context), views);
    }

    private static RemoteViews base(Context context) {
        RemoteViews views = new RemoteViews(context.getPackageName(), R.layout.widget);
        views.setOnClickPendingIntent(R.id.root, PendingIntent.getActivity(context, 0,
                new Intent(context, MainActivity.class), PendingIntent.FLAG_IMMUTABLE));
        return views;
    }

    private static void setNote(RemoteViews views, String note) {
        views.setTextViewText(R.id.note, note);
        views.setViewVisibility(R.id.note, note.isEmpty() ? View.GONE : View.VISIBLE);
    }
}
