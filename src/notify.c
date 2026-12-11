/* SCMusic - 桌面通知（libnotify，桌面会话为 xfce4-notifyd） */
#include "scmusic.h"

#include <libnotify/notify.h>

static gboolean          notify_ready;
static NotifyNotification *last_note;

void
sc_notify_init(void)
{
    if (notify_ready)
        return;
    if (!notify_init("SCMusic")) {
        sc_log("libnotify 初始化失败，通知将被禁用");
        return;
    }
    notify_ready = TRUE;
    sc_log("libnotify 已初始化（桌面通知由 xfce4-notifyd 呈现）");
}

static void
show_note(NotifyNotification *n)
{
    GError *err = NULL;
    if (!notify_notification_show(n, &err)) {
        sc_log("通知发送失败: %s", err ? err->message : "?");
        g_clear_error(&err);
    }
}

void
sc_notify_track(ScTrack *t)
{
    char *title, *artist, *album, *body;
    NotifyNotification *n;

    if (!notify_ready || !t)
        return;

    title  = sc_track_display_title(t);
    artist = sc_track_display_artist(t);
    album  = sc_track_display_album(t);
    body   = g_strdup_printf("%s — %s", artist, album);

    n = notify_notification_new(title, body, "scmusic");
    notify_notification_set_urgency(n, NOTIFY_URGENCY_LOW);
    notify_notification_set_hint(n, "desktop-entry",
                                g_variant_new_string("scmusic"));
    if (t->cover && g_file_test(t->cover, G_FILE_TEST_IS_REGULAR))
        notify_notification_set_hint(n, "image-path",
                                     g_variant_new_string(t->cover));

    if (last_note)
        g_object_unref(last_note);
    last_note = n;

    show_note(n);

    g_free(title);
    g_free(artist);
    g_free(album);
    g_free(body);
}

void
sc_notify_message(const char *title, const char *body)
{
    NotifyNotification *n;

    if (!notify_ready)
        return;
    n = notify_notification_new(title ? title : "SCMusic", body ? body : "", "scmusic");
    notify_notification_set_urgency(n, NOTIFY_URGENCY_NORMAL);
    show_note(n);
    g_object_unref(n);
}
