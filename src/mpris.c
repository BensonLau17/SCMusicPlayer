/* SCMusic - MPRIS2 over D-Bus
 *
 * 这是媒体控制的主路径：XFCE 媒体键、面板插件、锁屏媒体控制都通过它驱动播放器。
 *
 *   总线名  org.mpris.MediaPlayer2.scmusic
 *   对象路径 /org/mpris/MediaPlayer2
 *   接口    org.mpris.MediaPlayer2
 *           org.mpris.MediaPlayer2.Player
 */
#include "scmusic.h"

#include <gio/gio.h>
#include <string.h>

#define MPRIS_IFACE_ROOT   "org.mpris.MediaPlayer2"
#define MPRIS_IFACE_PLAYER "org.mpris.MediaPlayer2.Player"

static const char *INTROSPECTION_XML =
    "<node>"
    "  <interface name='org.mpris.MediaPlayer2'>"
    "    <method name='Raise'/>"
    "    <method name='Quit'/>"
    "    <property name='CanQuit' type='b' access='read'/>"
    "    <property name='CanRaise' type='b' access='read'/>"
    "    <property name='HasTrackList' type='b' access='read'/>"
    "    <property name='Identity' type='s' access='read'/>"
    "    <property name='DesktopEntry' type='s' access='read'/>"
    "    <property name='SupportedUriSchemes' type='as' access='read'/>"
    "    <property name='SupportedMimeTypes' type='as' access='read'/>"
    "  </interface>"
    "  <interface name='org.mpris.MediaPlayer2.Player'>"
    "    <method name='Next'/>"
    "    <method name='Previous'/>"
    "    <method name='Pause'/>"
    "    <method name='PlayPause'/>"
    "    <method name='Stop'/>"
    "    <method name='Play'/>"
    "    <method name='Seek'>"
    "      <arg name='Offset' type='x' direction='in'/>"
    "    </method>"
    "    <method name='SetPosition'>"
    "      <arg name='TrackId' type='o' direction='in'/>"
    "      <arg name='Position' type='x' direction='in'/>"
    "    </method>"
    "    <method name='OpenUri'>"
    "      <arg name='Uri' type='s' direction='in'/>"
    "    </method>"
    "    <signal name='Seeked'>"
    "      <arg name='Position' type='x'/>"
    "    </signal>"
    "    <property name='PlaybackStatus' type='s' access='read'/>"
    "    <property name='LoopStatus' type='s' access='readwrite'/>"
    "    <property name='Rate' type='d' access='readwrite'/>"
    "    <property name='Shuffle' type='b' access='readwrite'/>"
    "    <property name='Metadata' type='a{sv}' access='read'/>"
    "    <property name='Volume' type='d' access='readwrite'/>"
    "    <property name='Position' type='x' access='read'/>"
    "    <property name='MinimumRate' type='d' access='read'/>"
    "    <property name='MaximumRate' type='d' access='read'/>"
    "    <property name='CanGoNext' type='b' access='read'/>"
    "    <property name='CanGoPrevious' type='b' access='read'/>"
    "    <property name='CanPlay' type='b' access='read'/>"
    "    <property name='CanPause' type='b' access='read'/>"
    "    <property name='CanSeek' type='b' access='read'/>"
    "    <property name='CanControl' type='b' access='read'/>"
    "  </interface>"
    "</node>";

struct ScMpris {
    GApplication    *app;
    ScPlayer        *player;
    guint            owner_id;
    guint            reg_root;
    guint            reg_player;
    GDBusConnection *conn;
    GDBusNodeInfo   *node_info;

    ScMprisCmdCb     cb;
    gpointer         data;

    char            *status;        /* Playing / Paused / Stopped */
    char            *loop_status;   /* None / Track / Playlist */
    gboolean         shuffle;
    double           volume;
    gint64           position_us;
    GVariant        *metadata;
    gboolean         can_next;
    gboolean         can_prev;
    gboolean         has_track;
    guint            track_counter;
};

/* ------------------------------------------------------------ 辅助函数 -- */
static void
emit_properties_changed(ScMpris *m, const char *iface, const char *const *names)
{
    GVariantBuilder changed;
    GVariantBuilder invalidated;

    if (!m->conn || !names || !*names)
        return;

    g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&invalidated, G_VARIANT_TYPE("as"));

    for (int i = 0; names[i]; i++) {
        GVariant *v = NULL;
        const char *n = names[i];

        if (g_strcmp0(n, "PlaybackStatus") == 0)
            v = g_variant_new_string(m->status ? m->status : "Stopped");
        else if (g_strcmp0(n, "LoopStatus") == 0)
            v = g_variant_new_string(m->loop_status ? m->loop_status : "None");
        else if (g_strcmp0(n, "Shuffle") == 0)
            v = g_variant_new_boolean(m->shuffle);
        else if (g_strcmp0(n, "Volume") == 0)
            v = g_variant_new_double(m->volume);
        else if (g_strcmp0(n, "Metadata") == 0)
            v = m->metadata ? g_variant_ref(m->metadata) : g_variant_new_array(G_VARIANT_TYPE("{sv}"), NULL, 0);
        else if (g_strcmp0(n, "CanGoNext") == 0)
            v = g_variant_new_boolean(m->can_next);
        else if (g_strcmp0(n, "CanGoPrevious") == 0)
            v = g_variant_new_boolean(m->can_prev);
        else if (g_strcmp0(n, "CanPlay") == 0)
            v = g_variant_new_boolean(TRUE);
        else if (g_strcmp0(n, "CanPause") == 0)
            v = g_variant_new_boolean(TRUE);
        else if (g_strcmp0(n, "CanSeek") == 0)
            v = g_variant_new_boolean(m->has_track);
        else if (g_strcmp0(n, "CanControl") == 0)
            v = g_variant_new_boolean(TRUE);

        if (v)
            g_variant_builder_add(&changed, "{sv}", n, v);
    }

    g_dbus_connection_emit_signal(m->conn, NULL, SCM_MPRIS_PATH,
                                  "org.freedesktop.DBus.Properties",
                                  "PropertiesChanged",
                                  g_variant_new("(sa{sv}as)", iface, &changed, &invalidated),
                                  NULL);
    /* g_variant_new 已接管两个 builder 的所有权（内部做了 end） */
}

static void
send_cmd(ScMpris *m, const char *cmd, const char *sarg, gint64 iarg)
{
    if (m->cb)
        m->cb(cmd, sarg, iarg, m->data);
}

/* --------------------------------------------------- root 接口回调 -- */
static void
root_method_call(GDBusConnection *conn, const char *sender, const char *path,
                 const char *iface, const char *method, GVariant *params,
                 GDBusMethodInvocation *invocation, gpointer user_data)
{
    ScMpris *m = user_data;

    if (g_strcmp0(method, "Raise") == 0) {
        if (m->app)
            g_application_activate(m->app);
        g_dbus_method_invocation_return_value(invocation, NULL);
    } else if (g_strcmp0(method, "Quit") == 0) {
        g_dbus_method_invocation_return_value(invocation, NULL);
        if (m->app)
            g_application_quit(m->app);
    } else {
        g_dbus_method_invocation_return_dbus_error(invocation,
            "org.freedesktop.DBus.Error.UnknownMethod", "未知方法");
    }
}

static GVariant *
root_get_property(GDBusConnection *conn, const char *sender, const char *path,
                  const char *iface, const char *prop, GError **error,
                  gpointer user_data)
{
    ScMpris *m = user_data;

    if (g_strcmp0(prop, "CanQuit") == 0)
        return g_variant_new_boolean(TRUE);
    if (g_strcmp0(prop, "CanRaise") == 0)
        return g_variant_new_boolean(TRUE);
    if (g_strcmp0(prop, "HasTrackList") == 0)
        return g_variant_new_boolean(FALSE);
    if (g_strcmp0(prop, "Identity") == 0)
        return g_variant_new_string("SCMusic");
    if (g_strcmp0(prop, "DesktopEntry") == 0)
        return g_variant_new_string("scmusic");
    if (g_strcmp0(prop, "SupportedUriSchemes") == 0) {
        const char *schemes[] = { "file", NULL };
        return g_variant_new_strv(schemes, -1);
    }
    if (g_strcmp0(prop, "SupportedMimeTypes") == 0) {
        const char *types[] = {
            "audio/mpeg", "audio/x-mpegurl", "audio/mp4", "audio/flac",
            "audio/ogg", "audio/x-vorbis+ogg", "audio/opus", "audio/x-wav",
            "audio/x-ms-wma", "audio/x-m4a", "audio/aac", NULL
        };
        return g_variant_new_strv(types, -1);
    }

    g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY, "未知属性 %s", prop);
    return NULL;
}

/* ------------------------------------------------- player 接口回调 -- */
static void
player_method_call(GDBusConnection *conn, const char *sender, const char *path,
                   const char *iface, const char *method, GVariant *params,
                   GDBusMethodInvocation *invocation, gpointer user_data)
{
    ScMpris *m = user_data;

    if (g_strcmp0(method, "Next") == 0) {
        send_cmd(m, "Next", NULL, 0);
    } else if (g_strcmp0(method, "Previous") == 0) {
        send_cmd(m, "Previous", NULL, 0);
    } else if (g_strcmp0(method, "Pause") == 0) {
        send_cmd(m, "Pause", NULL, 0);
    } else if (g_strcmp0(method, "Play") == 0) {
        send_cmd(m, "Play", NULL, 0);
    } else if (g_strcmp0(method, "PlayPause") == 0) {
        send_cmd(m, "PlayPause", NULL, 0);
    } else if (g_strcmp0(method, "Stop") == 0) {
        send_cmd(m, "Stop", NULL, 0);
    } else if (g_strcmp0(method, "Seek") == 0) {
        gint64 offset = 0;
        g_variant_get(params, "(x)", &offset);
        send_cmd(m, "Seek", NULL, offset / 1000);     /* 微秒 -> 毫秒 */
    } else if (g_strcmp0(method, "SetPosition") == 0) {
        const char *track_id = NULL;
        gint64 pos = 0;
        g_variant_get(params, "(&ox)", &track_id, &pos);
        send_cmd(m, "SetPosition", NULL, pos / 1000);
    } else if (g_strcmp0(method, "OpenUri") == 0) {
        const char *uri = NULL;
        g_variant_get(params, "(&s)", &uri);
        send_cmd(m, "OpenUri", uri, 0);
    } else {
        g_dbus_method_invocation_return_dbus_error(invocation,
            "org.freedesktop.DBus.Error.UnknownMethod", "未知方法");
        return;
    }
    g_dbus_method_invocation_return_value(invocation, NULL);
}

static GVariant *
player_get_property(GDBusConnection *conn, const char *sender, const char *path,
                    const char *iface, const char *prop, GError **error,
                    gpointer user_data)
{
    ScMpris *m = user_data;

    if (g_strcmp0(prop, "PlaybackStatus") == 0)
        return g_variant_new_string(m->status ? m->status : "Stopped");
    if (g_strcmp0(prop, "LoopStatus") == 0)
        return g_variant_new_string(m->loop_status ? m->loop_status : "None");
    if (g_strcmp0(prop, "Rate") == 0)
        return g_variant_new_double(1.0);
    if (g_strcmp0(prop, "Shuffle") == 0)
        return g_variant_new_boolean(m->shuffle);
    if (g_strcmp0(prop, "Metadata") == 0) {
        if (m->metadata)
            return g_variant_ref(m->metadata);
        return g_variant_new_array(G_VARIANT_TYPE("{sv}"), NULL, 0);
    }
    if (g_strcmp0(prop, "Volume") == 0)
        return g_variant_new_double(m->volume);
    if (g_strcmp0(prop, "Position") == 0)
        return g_variant_new_int64(m->position_us);
    if (g_strcmp0(prop, "MinimumRate") == 0)
        return g_variant_new_double(1.0);
    if (g_strcmp0(prop, "MaximumRate") == 0)
        return g_variant_new_double(1.0);
    if (g_strcmp0(prop, "CanGoNext") == 0)
        return g_variant_new_boolean(m->can_next);
    if (g_strcmp0(prop, "CanGoPrevious") == 0)
        return g_variant_new_boolean(m->can_prev);
    if (g_strcmp0(prop, "CanPlay") == 0)
        return g_variant_new_boolean(TRUE);
    if (g_strcmp0(prop, "CanPause") == 0)
        return g_variant_new_boolean(TRUE);
    if (g_strcmp0(prop, "CanSeek") == 0)
        return g_variant_new_boolean(m->has_track);
    if (g_strcmp0(prop, "CanControl") == 0)
        return g_variant_new_boolean(TRUE);

    g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY, "未知属性 %s", prop);
    return NULL;
}

static gboolean
player_set_property(GDBusConnection *conn, const char *sender, const char *path,
                    const char *iface, const char *prop, GVariant *value,
                    GError **error, gpointer user_data)
{
    ScMpris *m = user_data;

    if (g_strcmp0(prop, "Volume") == 0) {
        double v = g_variant_get_double(value);
        send_cmd(m, "SetVolume", NULL, (gint64) (v * 1000.0));
        return TRUE;
    }
    if (g_strcmp0(prop, "Shuffle") == 0) {
        gboolean s = g_variant_get_boolean(value);
        send_cmd(m, "SetShuffle", s ? "1" : "0", 0);
        return TRUE;
    }
    if (g_strcmp0(prop, "LoopStatus") == 0) {
        const char *ls = g_variant_get_string(value, NULL);
        send_cmd(m, "SetLoopStatus", ls, 0);
        return TRUE;
    }
    if (g_strcmp0(prop, "Rate") == 0)
        return TRUE;    /* 不支持变速，静默接受 */

    g_set_error(error, G_DBUS_ERROR, G_DBUS_ERROR_PROPERTY_READ_ONLY, "属性只读: %s", prop);
    return FALSE;
}

static const GDBusInterfaceVTable vtable_root = {
    root_method_call, root_get_property, NULL, { 0 }
};
static const GDBusInterfaceVTable vtable_player = {
    player_method_call, player_get_property, player_set_property, { 0 }
};

/* ------------------------------------------------------------ 总线回调 -- */
static void
on_bus_acquired(GDBusConnection *conn, const char *name, gpointer user_data)
{
    ScMpris *m = user_data;
    GError *err = NULL;

    m->conn = conn;
    m->reg_root = g_dbus_connection_register_object(conn, SCM_MPRIS_PATH,
                     m->node_info->interfaces[0], &vtable_root, m, NULL, &err);
    if (!m->reg_root) {
        sc_log("注册 MPRIS root 接口失败: %s", err ? err->message : "?");
        g_clear_error(&err);
    }
    m->reg_player = g_dbus_connection_register_object(conn, SCM_MPRIS_PATH,
                     m->node_info->interfaces[1], &vtable_player, m, NULL, &err);
    if (!m->reg_player) {
        sc_log("注册 MPRIS Player 接口失败: %s", err ? err->message : "?");
        g_clear_error(&err);
    }
}

static void
on_name_acquired(GDBusConnection *conn, const char *name, gpointer user_data)
{
    sc_log("MPRIS 已就绪: %s", name);
}

static void
on_name_lost(GDBusConnection *conn, const char *name, gpointer user_data)
{
    sc_log("MPRIS 名称丢失: %s", name);
}

/* ------------------------------------------------------------------ 对外 -- */
ScMpris *
sc_mpris_new(GApplication *app, ScPlayer *player)
{
    ScMpris *m = g_new0(ScMpris, 1);
    GError *err = NULL;

    m->app = app;
    m->player = player;
    m->status = g_strdup("Stopped");
    m->loop_status = g_strdup("None");
    m->volume = 0.8;
    m->can_next = FALSE;
    m->can_prev = FALSE;
    m->has_track = FALSE;

    m->node_info = g_dbus_node_info_new_for_xml(INTROSPECTION_XML, &err);
    if (!m->node_info) {
        sc_log("MPRIS introspection 解析失败: %s", err ? err->message : "?");
        g_clear_error(&err);
    }

    m->owner_id = g_bus_own_name(G_BUS_TYPE_SESSION, SCM_MPRIS_NAME,
                                 G_BUS_NAME_OWNER_FLAGS_NONE,
                                 on_bus_acquired, on_name_acquired, on_name_lost,
                                 m, NULL);
    return m;
}

void
sc_mpris_free(ScMpris *m)
{
    if (!m)
        return;
    if (m->owner_id)
        g_bus_unown_name(m->owner_id);
    if (m->conn) {
        if (m->reg_root)
            g_dbus_connection_unregister_object(m->conn, m->reg_root);
        if (m->reg_player)
            g_dbus_connection_unregister_object(m->conn, m->reg_player);
    }
    if (m->metadata)
        g_variant_unref(m->metadata);
    if (m->node_info)
        g_dbus_node_info_unref(m->node_info);
    g_free(m->status);
    g_free(m->loop_status);
    g_free(m);
}

void
sc_mpris_set_handler(ScMpris *m, ScMprisCmdCb cb, gpointer data)
{
    if (!m)
        return;
    m->cb = cb;
    m->data = data;
}

void
sc_mpris_set_metadata(ScMpris *m, ScTrack *t)
{
    GVariantBuilder b;
    char *trackid;
    char *title, *artist, *album;

    if (!m)
        return;

    if (m->metadata) {
        g_variant_unref(m->metadata);
        m->metadata = NULL;
    }

    if (!t) {
        m->has_track = FALSE;
        emit_properties_changed(m, MPRIS_IFACE_PLAYER,
            (const char *[]){ "Metadata", "CanSeek", NULL });
        return;
    }

    m->has_track = TRUE;
    m->track_counter++;
    trackid = g_strdup_printf("/org/mpris/MediaPlayer2/scmusic/track/%u", m->track_counter);

    title = sc_track_display_title(t);
    artist = sc_track_display_artist(t);
    album = sc_track_display_album(t);

    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&b, "{sv}", "mpris:trackid",
                          g_variant_new_object_path(trackid));
    g_variant_builder_add(&b, "{sv}", "mpris:length",
                          g_variant_new_int64(t->duration_ms * 1000));
    g_variant_builder_add(&b, "{sv}", "xesam:title", g_variant_new_string(title));
    {
        const char *artists[] = { artist, NULL };
        g_variant_builder_add(&b, "{sv}", "xesam:artist",
                              g_variant_new_strv(artists, -1));
    }
    g_variant_builder_add(&b, "{sv}", "xesam:album", g_variant_new_string(album));
    if (t->genre && *t->genre) {
        const char *genres[] = { t->genre, NULL };
        g_variant_builder_add(&b, "{sv}", "xesam:genre",
                              g_variant_new_strv(genres, -1));
    }
    if (t->track_no > 0)
        g_variant_builder_add(&b, "{sv}", "xesam:trackNumber",
                              g_variant_new_int32(t->track_no));
    if (t->year > 0) {
        char *created = g_strdup_printf("%d-01-01T00:00:00Z", t->year);
        g_variant_builder_add(&b, "{sv}", "xesam:contentCreated",
                              g_variant_new_string(created));
        g_free(created);
    }
    if (t->uri)
        g_variant_builder_add(&b, "{sv}", "xesam:url", g_variant_new_string(t->uri));
    if (t->cover) {
        char *cu = g_filename_to_uri(t->cover, NULL, NULL);
        if (cu) {
            g_variant_builder_add(&b, "{sv}", "mpris:artUrl", g_variant_new_string(cu));
            g_free(cu);
        }
    }

    m->metadata = g_variant_ref_sink(g_variant_builder_end(&b));

    g_free(trackid);
    g_free(title);
    g_free(artist);
    g_free(album);

    emit_properties_changed(m, MPRIS_IFACE_PLAYER,
        (const char *[]){ "Metadata", "CanSeek", NULL });
}

void
sc_mpris_set_playback_status(ScMpris *m, gboolean playing)
{
    const char *st;
    if (!m)
        return;
    st = playing ? "Playing" : (m->has_track ? "Paused" : "Stopped");
    if (g_strcmp0(st, m->status) == 0)
        return;
    g_free(m->status);
    m->status = g_strdup(st);
    emit_properties_changed(m, MPRIS_IFACE_PLAYER,
        (const char *[]){ "PlaybackStatus", NULL });
}

void
sc_mpris_set_position(ScMpris *m, gint64 pos_ms)
{
    if (!m)
        return;
    m->position_us = pos_ms * 1000;
    /* MPRIS 规范要求 Position 不通过 PropertiesChanged 广播，客户端会主动读 */
}

void
sc_mpris_set_volume(ScMpris *m, double vol)
{
    if (!m)
        return;
    if (ABS(m->volume - vol) < 0.001)
        return;
    m->volume = vol;
    emit_properties_changed(m, MPRIS_IFACE_PLAYER,
        (const char *[]){ "Volume", NULL });
}

void
sc_mpris_set_capabilities(ScMpris *m, gboolean can_next, gboolean can_prev)
{
    if (!m)
        return;
    if (m->can_next == can_next && m->can_prev == can_prev)
        return;
    m->can_next = can_next;
    m->can_prev = can_prev;
    emit_properties_changed(m, MPRIS_IFACE_PLAYER,
        (const char *[]){ "CanGoNext", "CanGoPrevious", NULL });
}

void
sc_mpris_emit_seeked(ScMpris *m, gint64 pos_ms)
{
    if (!m || !m->conn)
        return;
    m->position_us = pos_ms * 1000;
    g_dbus_connection_emit_signal(m->conn, NULL, SCM_MPRIS_PATH,
                                  MPRIS_IFACE_PLAYER, "Seeked",
                                  g_variant_new("(x)", m->position_us), NULL);
}
