/* SCMusic - 播放器（GStreamer playbin / playbin3） */
#include "scmusic.h"

#include <gst/gst.h>
#include <string.h>

/* playbin 的 flags 位：只保留音频 + 软件音量，避免带封面的文件弹出视频窗口 */
#define SCM_PLAY_FLAGS_AUDIO       (1 << 1)
#define SCM_PLAY_FLAGS_SOFT_VOLUME (1 << 10)

struct ScPlayer {
    GstElement *playbin;
    GstBus     *bus;
    guint       bus_id;
    guint       tick_id;
    ScTrack    *current;
    gboolean    playing;
    gboolean    pending_play;
    double      volume;
    gint64      duration_ms;

    ScPlayerTrackCb on_track;
    ScPlayerStateCb on_state;
    ScPlayerPosCb   on_pos;
    ScPlayerVolCb   on_vol;
    ScPlayerErrorCb on_err;
    ScPlayerEosCb   on_eos;
    gpointer        data;
};

static void
emit_state(ScPlayer *p)
{
    if (p->on_state)
        p->on_state(p, p->playing, p->data);
}

static gboolean
tick_cb(gpointer data)
{
    ScPlayer *p = data;
    gint64 pos = 0, dur = 0;

    if (!p->playbin)
        return G_SOURCE_REMOVE;

    if (gst_element_query_position(p->playbin, GST_FORMAT_TIME, &pos))
        pos /= GST_MSECOND;
    else
        pos = 0;
    if (gst_element_query_duration(p->playbin, GST_FORMAT_TIME, &dur)) {
        dur /= GST_MSECOND;
        if (dur > 0)
            p->duration_ms = dur;
    }
    if (p->on_pos)
        p->on_pos(p, pos, p->duration_ms, p->data);
    return G_SOURCE_CONTINUE;
}

static void
start_tick(ScPlayer *p)
{
    if (!p->tick_id)
        p->tick_id = g_timeout_add(250, tick_cb, p);
}

static void
stop_tick(ScPlayer *p)
{
    if (p->tick_id) {
        g_source_remove(p->tick_id);
        p->tick_id = 0;
    }
}

static gboolean
bus_cb(GstBus *bus, GstMessage *msg, gpointer data)
{
    ScPlayer *p = data;

    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_EOS:
        sc_log("播放结束 (EOS)");
        p->playing = FALSE;
        stop_tick(p);
        if (p->playbin)
            gst_element_set_state(p->playbin, GST_STATE_NULL);
        emit_state(p);
        if (p->on_eos)
            p->on_eos(p, p->data);
        break;

    case GST_MESSAGE_ERROR: {
        GError *err = NULL;
        char *dbg = NULL;
        gst_message_parse_error(msg, &err, &dbg);
        sc_log("GStreamer 错误: %s (%s)", err ? err->message : "?", dbg ? dbg : "");
        p->playing = FALSE;
        stop_tick(p);
        emit_state(p);
        if (p->on_err)
            p->on_err(p, err ? err->message : "未知错误", p->data);
        g_clear_error(&err);
        g_free(dbg);
        break;
    }

    case GST_MESSAGE_STATE_CHANGED: {
        GstState old, new_state, pending;
        if (GST_MESSAGE_SRC(msg) != GST_OBJECT(p->playbin))
            break;
        gst_message_parse_state_changed(msg, &old, &new_state, &pending);
        if (new_state == GST_STATE_PLAYING) {
            if (!p->playing) {
                p->playing = TRUE;
                start_tick(p);
                emit_state(p);
            }
        } else if (new_state == GST_STATE_PAUSED || new_state == GST_STATE_READY ||
                   new_state == GST_STATE_NULL) {
            if (p->playing && !p->pending_play) {
                p->playing = FALSE;
                stop_tick(p);
                emit_state(p);
            }
        }
        break;
    }

    default:
        break;
    }
    return TRUE;
}

ScPlayer *
sc_player_new(void)
{
    ScPlayer *p = g_new0(ScPlayer, 1);
    p->volume = 0.8;
    return p;
}

gboolean
sc_player_init(ScPlayer *p, GError **err)
{
    GstElement *el;

    if (!p)
        return FALSE;
    if (p->playbin)
        return TRUE;

    el = gst_element_factory_make("playbin", "scmusic-playbin");
    if (!el) {
        sc_log("playbin 不可用，尝试 playbin3");
        el = gst_element_factory_make("playbin3", "scmusic-playbin3");
    }
    if (!el) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                    "GStreamer 缺少 playbin/playbin3 插件（请安装 gstreamer1.0-plugins-base）");
        return FALSE;
    }

    p->playbin = el;
    g_object_set(p->playbin, "flags",
                 (guint) (SCM_PLAY_FLAGS_AUDIO | SCM_PLAY_FLAGS_SOFT_VOLUME), NULL);
    g_object_set(p->playbin, "volume", p->volume, NULL);

    p->bus = gst_element_get_bus(p->playbin);
    p->bus_id = gst_bus_add_watch(p->bus, bus_cb, p);

    sc_log("播放器就绪: %s", G_OBJECT_TYPE_NAME(p->playbin));
    return TRUE;
}

void
sc_player_free(ScPlayer *p)
{
    if (!p)
        return;
    stop_tick(p);
    if (p->bus_id) {
        g_source_remove(p->bus_id);
        p->bus_id = 0;
    }
    if (p->playbin) {
        gst_element_set_state(p->playbin, GST_STATE_NULL);
        if (p->bus)
            gst_object_unref(p->bus);
        gst_object_unref(p->playbin);
    }
    sc_track_free(p->current);
    g_free(p);
}

void
sc_player_set_callbacks(ScPlayer *p,
                        ScPlayerTrackCb on_track,
                        ScPlayerStateCb on_state,
                        ScPlayerPosCb   on_pos,
                        ScPlayerVolCb   on_vol,
                        ScPlayerErrorCb on_err,
                        ScPlayerEosCb   on_eos,
                        gpointer data)
{
    if (!p)
        return;
    p->on_track = on_track;
    p->on_state = on_state;
    p->on_pos   = on_pos;
    p->on_vol   = on_vol;
    p->on_err   = on_err;
    p->on_eos   = on_eos;
    p->data     = data;
}

ScTrack *
sc_player_current(ScPlayer *p)
{
    return p ? p->current : NULL;
}

void
sc_player_set_track(ScPlayer *p, ScTrack *t, gboolean autoplay)
{
    if (!p || !p->playbin)
        return;

    stop_tick(p);
    gst_element_set_state(p->playbin, GST_STATE_NULL);

    sc_track_free(p->current);
    p->current = t ? sc_track_copy(t) : NULL;
    p->duration_ms = p->current ? p->current->duration_ms : 0;
    p->playing = FALSE;

    if (!p->current || !p->current->uri) {
        emit_state(p);
        if (p->on_track)
            p->on_track(p, NULL, p->data);
        return;
    }

    g_object_set(p->playbin, "uri", p->current->uri, NULL);
    sc_log("载入曲目: %s", p->current->path ? p->current->path : p->current->uri);

    if (p->on_track)
        p->on_track(p, p->current, p->data);

    p->pending_play = autoplay;
    gst_element_set_state(p->playbin, autoplay ? GST_STATE_PLAYING : GST_STATE_PAUSED);
    p->pending_play = FALSE;
}

void
sc_player_play(ScPlayer *p)
{
    if (!p || !p->playbin || !p->current)
        return;
    p->pending_play = TRUE;
    gst_element_set_state(p->playbin, GST_STATE_PLAYING);
    p->pending_play = FALSE;
}

void
sc_player_pause(ScPlayer *p)
{
    if (!p || !p->playbin)
        return;
    gst_element_set_state(p->playbin, GST_STATE_PAUSED);
}

void
sc_player_stop(ScPlayer *p)
{
    if (!p || !p->playbin)
        return;
    stop_tick(p);
    gst_element_set_state(p->playbin, GST_STATE_NULL);
    p->playing = FALSE;
    emit_state(p);
}

void
sc_player_toggle(ScPlayer *p)
{
    if (!p)
        return;
    if (p->playing)
        sc_player_pause(p);
    else
        sc_player_play(p);
}

void
sc_player_seek_ms(ScPlayer *p, gint64 ms)
{
    if (!p || !p->playbin || !p->current)
        return;
    if (ms < 0)
        ms = 0;
    if (p->duration_ms > 0 && ms > p->duration_ms)
        ms = p->duration_ms;
    gst_element_seek_simple(p->playbin, GST_FORMAT_TIME,
                            GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT,
                            ms * GST_MSECOND);
    sc_log("跳转 -> %" G_GINT64_FORMAT " ms", ms);
}

void
sc_player_set_volume(ScPlayer *p, double vol)
{
    if (!p)
        return;
    p->volume = CLAMP(vol, 0.0, 1.0);
    if (p->playbin)
        g_object_set(p->playbin, "volume", p->volume, NULL);
    if (p->on_vol)
        p->on_vol(p, p->volume, p->data);
}

double
sc_player_get_volume(ScPlayer *p)
{
    return p ? p->volume : 0.0;
}

gboolean
sc_player_is_playing(ScPlayer *p)
{
    return p ? p->playing : FALSE;
}

gint64
sc_player_position_ms(ScPlayer *p)
{
    gint64 pos = 0;
    if (!p || !p->playbin)
        return 0;
    if (gst_element_query_position(p->playbin, GST_FORMAT_TIME, &pos))
        return pos / GST_MSECOND;
    return 0;
}

gint64
sc_player_duration_ms(ScPlayer *p)
{
    gint64 dur = 0;
    if (!p)
        return 0;
    if (p->playbin && gst_element_query_duration(p->playbin, GST_FORMAT_TIME, &dur)) {
        dur /= GST_MSECOND;
        if (dur > 0)
            p->duration_ms = dur;
    }
    return p->duration_ms;
}
