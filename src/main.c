/* SCMusic - 程序入口：GApplication（单实例 + D-Bus）、命令行接口、动作实现 */
#include "app.h"

#include <glib/gi18n.h>
#include <gst/gst.h>
#include <locale.h>
#include <string.h>
#include <stdlib.h>

/* ------------------------------------------------------------ 命令行选项 -- */
static gboolean  o_play, o_pause, o_playpause, o_stop, o_next, o_prev;
static gboolean  o_seek_fwd, o_seek_back, o_vol_up, o_vol_down;
static gboolean  o_hidden, o_debug, o_version, o_quit;
static gint      o_set_volume = -1;
static char    **o_add;
static char     *o_add_folder;
static char     *o_play_file;
static char     *o_scan;
static char     *o_import;
static char     *o_export;

/* GOptionContext 只会覆盖本次命令行里出现的选项，不会把没出现的置回默认值。
 * 由于主实例会反复处理远程调用（媒体键快捷键），必须在每次解析前复位，
 * 否则上一次的 --scan / --add 会跟着 --next 一起再执行一遍。 */
static void
reset_options(void)
{
    o_play = o_pause = o_playpause = o_stop = o_next = o_prev = FALSE;
    o_seek_fwd = o_seek_back = o_vol_up = o_vol_down = FALSE;
    o_hidden = o_debug = o_version = o_quit = FALSE;
    o_set_volume = -1;
    g_clear_pointer(&o_add, g_strfreev);
    g_clear_pointer(&o_add_folder, g_free);
    g_clear_pointer(&o_play_file, g_free);
    g_clear_pointer(&o_scan, g_free);
    g_clear_pointer(&o_import, g_free);
    g_clear_pointer(&o_export, g_free);
}

static const GOptionEntry entries[] = {
    { "play",         0, 0, G_OPTION_ARG_NONE,        &o_play,       N_("开始播放"), NULL },
    { "pause",        0, 0, G_OPTION_ARG_NONE,        &o_pause,      N_("暂停播放"), NULL },
    { "play-pause",   0, 0, G_OPTION_ARG_NONE,        &o_playpause,  N_("播放/暂停切换"), NULL },
    { "stop",         0, 0, G_OPTION_ARG_NONE,        &o_stop,       N_("停止播放"), NULL },
    { "next",         0, 0, G_OPTION_ARG_NONE,        &o_next,       N_("下一曲"), NULL },
    { "previous",     0, 0, G_OPTION_ARG_NONE,        &o_prev,       N_("上一曲"), NULL },
    { "seek-forward", 0, 0, G_OPTION_ARG_NONE,        &o_seek_fwd,   N_("快进 10 秒"), NULL },
    { "seek-backward",0, 0, G_OPTION_ARG_NONE,        &o_seek_back,  N_("快退 10 秒"), NULL },
    { "volume-up",    0, 0, G_OPTION_ARG_NONE,        &o_vol_up,     N_("音量 +5%"), NULL },
    { "volume-down",  0, 0, G_OPTION_ARG_NONE,        &o_vol_down,   N_("音量 -5%"), NULL },
    { "set-volume",   0, 0, G_OPTION_ARG_INT,         &o_set_volume, N_("设置音量（0-100）"), N_("PERCENT") },
    { "add",          0, 0, G_OPTION_ARG_STRING_ARRAY,&o_add,        N_("加入播放列表（可重复）"), N_("PATH") },
    { "add-folder",   0, 0, G_OPTION_ARG_STRING,      &o_add_folder, N_("把目录内音频加入播放列表"), N_("DIR") },
    { "play-file",    0, 0, G_OPTION_ARG_STRING,      &o_play_file,  N_("立即播放指定文件"), N_("PATH") },
    { "scan",         0, 0, G_OPTION_ARG_STRING,      &o_scan,       N_("扫描目录进媒体库"), N_("DIR") },
    { "import-playlist", 0, 0, G_OPTION_ARG_STRING,   &o_import,     N_("导入 M3U/PLS 播放列表"), N_("FILE") },
    { "export-playlist", 0, 0, G_OPTION_ARG_STRING,   &o_export,     N_("导出播放列表到 M3U/PLS"), N_("FILE") },
    { "hidden",       0, 0, G_OPTION_ARG_NONE,        &o_hidden,     N_("不显示窗口（仅后台/媒体键）"), NULL },
    { "quit",         0, 0, G_OPTION_ARG_NONE,        &o_quit,       N_("退出正在运行的实例"), NULL },
    { "debug",        0, 0, G_OPTION_ARG_NONE,        &o_debug,      N_("输出调试日志"), NULL },
    { "version",      0, 0, G_OPTION_ARG_NONE,        &o_version,    N_("显示版本"), NULL },
    { NULL, 0, 0, 0, NULL, NULL, NULL }
};

#define SCM_VERSION "1.0.0"

static ScApp *A;      /* 全局应用状态 */

static void save_state(ScApp *a);

/* ------------------------------------------------------------ 辅助函数 -- */
static void
update_caps(ScApp *a)
{
    int n = sc_playlist_size(a->playlist);
    sc_mpris_set_capabilities(a->mpris, n > 0, n > 0);
}

static void
load_track(ScApp *a, int idx, gboolean autoplay)
{
    ScTrack *t;

    if (idx < 0 || idx >= sc_playlist_size(a->playlist)) {
        a->current_index = -1;
        sc_player_stop(a->player);
        sc_mpris_set_metadata(a->mpris, NULL);
        sc_mpris_set_playback_status(a->mpris, FALSE);
        return;
    }

    a->current_index = idx;
    a->duration_synced = FALSE;
    t = sc_playlist_get(a->playlist, idx);
    sc_player_set_track(a->player, t, autoplay);
    sc_ui_select_current(a);
}

static gboolean
restore_position_cb(gpointer data)
{
    ScApp *a = data;
    if (a->config && a->config->last_position > 0 && a->current_index >= 0)
        sc_player_seek_ms(a->player, a->config->last_position);
    return G_SOURCE_REMOVE;
}

/* ------------------------------------------------------------ 播放器回调 -- */
static void
on_track(ScPlayer *p, ScTrack *t, gpointer data)
{
    ScApp *a = data;
    sc_ui_update_track(a, t);
    sc_mpris_set_metadata(a->mpris, t);
    if (t && sc_player_is_playing(p))
        sc_notify_track(t);
}

static void
on_state(ScPlayer *p, gboolean playing, gpointer data)
{
    ScApp *a = data;
    sc_ui_update_state(a, playing);
    sc_mpris_set_playback_status(a->mpris, playing);
    /* 跳转引起的 PAUSED→PLAYING 抖动不弹通知，只有真正的播放才弹。 */
    if (playing && sc_player_current(p)
        && g_get_monotonic_time() >= a->seek_guard_us)
        sc_notify_track(sc_player_current(p));
}

static void
on_pos(ScPlayer *p, gint64 pos_ms, gint64 dur_ms, gpointer data)
{
    ScApp *a = data;
    ScTrack *cur = sc_player_current(p);

    /* TagLib 报的时长有时不准（尤其 VBR MP3），以 GStreamer 实际时长为准，
     * 并回写到播放列表 / 媒体库 / MPRIS，保证面板与锁屏显示正确。 */
    if (cur && dur_ms > 0 && !a->duration_synced &&
        ABS(dur_ms - cur->duration_ms) > 500) {
        ScTrack *pl = sc_playlist_get(a->playlist, a->current_index);
        a->duration_synced = TRUE;
        cur->duration_ms = dur_ms;
        if (pl)
            pl->duration_ms = dur_ms;
        sc_library_update_duration(a->library, cur->path, dur_ms);
        sc_mpris_set_metadata(a->mpris, cur);
        if (a->playlist_view)
            sc_ui_refresh_playlist(a);
    }

    sc_ui_update_position(a, pos_ms, dur_ms);
    sc_mpris_set_position(a->mpris, pos_ms);
}

static void
on_vol(ScPlayer *p, double vol, gpointer data)
{
    ScApp *a = data;
    if (a->config)
        a->config->volume = vol;
    if (a->vol_scale) {
        a->suppress_vol = TRUE;
        gtk_range_set_value(GTK_RANGE(a->vol_scale), vol * 100.0);
        a->suppress_vol = FALSE;
    }
    sc_mpris_set_volume(a->mpris, vol);
}

static void
on_err(ScPlayer *p, const char *msg, gpointer data)
{
    ScApp *a = data;
    sc_log("播放错误: %s", msg ? msg : "?");
    sc_ui_set_status(a, msg ? msg : _("播放出错"));
    sc_notify_message(_("SCMusic 播放出错"), msg);
}

static void
on_eos(ScPlayer *p, gpointer data)
{
    sc_app_next((ScApp *) data);
}

/* ------------------------------------------------------------- 动作实现 -- */
void
sc_app_play_index(ScApp *a, int idx)
{
    load_track(a, idx, TRUE);
    update_caps(a);
}

void
sc_app_next(ScApp *a)
{
    int n = sc_playlist_size(a->playlist);
    int next;

    if (n == 0)
        return;
    if (a->config && a->config->shuffle) {
        next = g_random_int_range(0, n);
    } else {
        next = a->current_index + 1;
        if (next >= n) {
            if (a->config && a->config->repeat)
                next = 0;
            else {
                sc_player_stop(a->player);
                sc_ui_set_status(a, _("播放列表结束"));
                return;
            }
        }
    }
    load_track(a, next, TRUE);
}

void
sc_app_prev(ScApp *a)
{
    int n = sc_playlist_size(a->playlist);
    int prev;

    if (n == 0)
        return;
    /* 播放超过 3 秒时回到本曲开头 */
    if (sc_player_position_ms(a->player) > 3000) {
        sc_app_seek(a, 0);
        return;
    }
    prev = a->current_index - 1;
    if (prev < 0)
        prev = (a->config && a->config->repeat) ? n - 1 : 0;
    load_track(a, prev, TRUE);
}

void
sc_app_play(ScApp *a)
{
    if (a->current_index < 0) {
        if (sc_playlist_size(a->playlist) > 0)
            load_track(a, 0, TRUE);
        return;
    }
    sc_player_play(a->player);
}

void
sc_app_pause(ScApp *a)
{
    sc_player_pause(a->player);
}

void
sc_app_toggle(ScApp *a)
{
    if (a->current_index < 0) {
        if (sc_playlist_size(a->playlist) > 0) {
            load_track(a, 0, TRUE);
            return;
        }
        sc_ui_set_status(a, _("播放列表为空"));
        return;
    }
    sc_player_toggle(a->player);
}

void
sc_app_stop(ScApp *a)
{
    sc_player_stop(a->player);
}

void
sc_app_seek(ScApp *a, gint64 ms)
{
    /* flush seek 会让管线 PAUSED→PLAYING，on_state 因此收到 playing=TRUE，
     * 误当成“开始播放”而弹曲目通知。跳转本身不该弹通知，
     * 这里在跳转后的 800ms 内抑制。 */
    a->seek_guard_us = g_get_monotonic_time() + 800 * 1000;
    sc_player_seek_ms(a->player, ms);
    sc_mpris_emit_seeked(a->mpris, ms);
}

void
sc_app_seek_relative(ScApp *a, gint64 delta_ms)
{
    gint64 pos = sc_player_position_ms(a->player);
    gint64 dur = sc_player_duration_ms(a->player);
    gint64 target = pos + delta_ms;

    if (target < 0)
        target = 0;
    if (dur > 0 && target > dur)
        target = dur;
    sc_app_seek(a, target);
}

void
sc_app_set_volume(ScApp *a, double v)
{
    sc_player_set_volume(a->player, v);
    if (a->config)
        a->config->volume = sc_player_get_volume(a->player);
}

void
sc_app_volume_step(ScApp *a, double delta)
{
    sc_app_set_volume(a, sc_player_get_volume(a->player) + delta);
}

void
sc_app_add_files(ScApp *a, char **files, gboolean play_first)
{
    int added = 0;
    int first_new = -1;

    if (!files)
        return;
    for (int i = 0; files[i]; i++) {
        char *abs;
        int dup;

        if (g_path_is_absolute(files[i]))
            abs = g_strdup(files[i]);
        else
            abs = g_canonicalize_filename(files[i], NULL);

        /* 已经在播放列表里的文件不重复加入，避免 --add-folder 之后出现重复曲目 */
        dup = sc_playlist_index_of(a->playlist, abs);
        if (dup >= 0) {
            sc_log("已在播放列表中，跳过: %s", abs);
            if (first_new < 0)
                first_new = dup;
            g_free(abs);
            continue;
        }

        if (g_file_test(abs, G_FILE_TEST_IS_DIR)) {
            GDir *gd = g_dir_open(abs, 0, NULL);
            const char *name;
            if (gd) {
                while ((name = g_dir_read_name(gd))) {
                    char *full = g_build_filename(abs, name, NULL);
                    if (g_file_test(full, G_FILE_TEST_IS_REGULAR) && sc_is_audio_file(full)) {
                        ScTrack *t = sc_track_new();
                        ScTags tags;
                        sc_track_set_path(t, full);
                        if (sc_tags_read(full, &tags)) {
                            t->title = g_strdup(tags.title);
                            t->artist = g_strdup(tags.artist);
                            t->album = g_strdup(tags.album);
                            t->genre = g_strdup(tags.genre);
                            t->track_no = tags.track_no;
                            t->year = tags.year;
                            t->duration_ms = tags.duration_ms;
                            t->cover = sc_cover_export(&tags, full);
                            if (!t->cover)
                                t->cover = sc_cover_find_local(full);
                            sc_tags_clear(&tags);
                        }
                        sc_playlist_add(a->playlist, t);
                        if (first_new < 0)
                            first_new = sc_playlist_size(a->playlist) - 1;
                        added++;
                    }
                    g_free(full);
                }
                g_dir_close(gd);
            }
        } else if (g_file_test(abs, G_FILE_TEST_IS_REGULAR) && sc_is_audio_file(abs)) {
            ScTrack *t = sc_track_new();
            ScTags tags;
            sc_track_set_path(t, abs);
            if (sc_tags_read(abs, &tags)) {
                t->title = g_strdup(tags.title);
                t->artist = g_strdup(tags.artist);
                t->album = g_strdup(tags.album);
                t->genre = g_strdup(tags.genre);
                t->track_no = tags.track_no;
                t->year = tags.year;
                t->duration_ms = tags.duration_ms;
                t->cover = sc_cover_export(&tags, abs);
                if (!t->cover)
                    t->cover = sc_cover_find_local(abs);
                sc_tags_clear(&tags);
            }
            sc_playlist_add(a->playlist, t);
            if (first_new < 0)
                first_new = sc_playlist_size(a->playlist) - 1;
            added++;
        } else {
            sc_log("跳过非音频文件: %s", abs);
        }
        g_free(abs);
    }

    if (added > 0) {
        sc_ui_refresh_playlist(a);
        update_caps(a);
        char *msg = g_strdup_printf(_("已加入 %d 首"), added);
        sc_ui_set_status(a, msg);
        g_free(msg);
        if (play_first && first_new >= 0)
            load_track(a, first_new, TRUE);
    }
}

void
sc_app_add_folder(ScApp *a, const char *dir)
{
    char *files[2];
    files[0] = (char *) dir;
    files[1] = NULL;
    sc_app_add_files(a, files, TRUE);
}

void
sc_app_scan_library(ScApp *a, const char *dir)
{
    GError *err = NULL;
    int n;

    if (!dir)
        return;
    sc_ui_set_status(a, _("正在扫描…"));
    n = sc_library_scan_dir(a->library, dir, &err);
    if (n < 0) {
        sc_ui_set_status(a, err ? err->message : _("扫描失败"));
        g_clear_error(&err);
        return;
    }
    /* 记住这个目录 */
    if (a->config) {
        gboolean found = FALSE;
        for (guint i = 0; i < a->config->music_dirs->len; i++) {
            if (g_strcmp0(g_ptr_array_index(a->config->music_dirs, i), dir) == 0) {
                found = TRUE;
                break;
            }
        }
        if (!found)
            g_ptr_array_add(a->config->music_dirs, g_strdup(dir));
        sc_config_save(a->config);
    }
    sc_ui_refresh_library(a, a->search_entry
                             ? gtk_entry_get_text(GTK_ENTRY(a->search_entry))
                             : NULL);
    char *msg = g_strdup_printf(_("扫描完成：新增/更新 %d 首"), n);
    sc_ui_set_status(a, msg);
    g_free(msg);
}

void
sc_app_import_playlist(ScApp *a, const char *file)
{
    GError *err = NULL;
    int n = sc_playlist_import(a->playlist, file, &err);

    if (n < 0) {
        sc_ui_set_status(a, err ? err->message : _("导入失败"));
        g_clear_error(&err);
        return;
    }
    sc_ui_refresh_playlist(a);
    update_caps(a);
    char *msg = g_strdup_printf(_("已导入 %d 首"), n);
    sc_ui_set_status(a, msg);
    g_free(msg);
}

void
sc_app_export_playlist(ScApp *a, const char *file)
{
    GError *err = NULL;
    gboolean ok;
    char *low = g_ascii_strdown(file, -1);

    if (g_str_has_suffix(low, ".pls"))
        ok = sc_playlist_save_pls(a->playlist, file, &err);
    else
        ok = sc_playlist_save_m3u(a->playlist, file, &err);
    g_free(low);

    if (!ok) {
        sc_ui_set_status(a, err ? err->message : _("导出失败"));
        g_clear_error(&err);
        return;
    }
    char *msg = g_strdup_printf(_("已导出到 %s"), file);
    sc_ui_set_status(a, msg);
    g_free(msg);
}

void
sc_app_open_uri(ScApp *a, const char *uri)
{
    char *path;

    if (!uri)
        return;
    if (g_str_has_prefix(uri, "file://")) {
        path = g_filename_from_uri(uri, NULL, NULL);
    } else {
        path = g_strdup(uri);
    }
    if (!path)
        return;
    char *files[2] = { path, NULL };
    sc_app_add_files(a, files, TRUE);
    g_free(path);
}

void
sc_app_quit(ScApp *a)
{
    save_state(a);
    sc_player_stop(a->player);
    if (a->app)
        g_application_quit(a->app);
}

/* --------------------------------------------------------- MPRIS 命令处理 -- */
static void
save_state(ScApp *a)
{
    if (!a)
        return;

    /* 保存播放列表与播放状态，供下次启动恢复 */
    if (sc_playlist_size(a->playlist) > 0) {
        char *dir = sc_data_dir();
        char *pl = g_build_filename(dir, "playlist.m3u", NULL);
        GError *err = NULL;
        if (sc_playlist_save_m3u(a->playlist, pl, &err)) {
            if (a->config) {
                g_free(a->config->playlist_file);
                a->config->playlist_file = g_strdup(pl);
            }
        } else {
            g_clear_error(&err);
        }
        g_free(dir);
        g_free(pl);
    }
    if (a->config) {
        ScTrack *cur = sc_player_current(a->player);
        g_free(a->config->last_track);
        a->config->last_track = cur && cur->path ? g_strdup(cur->path) : NULL;
        a->config->last_position = sc_player_position_ms(a->player);
        a->config->volume = sc_player_get_volume(a->player);
        sc_config_save(a->config);
    }
}

static gboolean
quit_idle_cb(gpointer data)
{
    ScApp *a = data;
    sc_app_quit(a);
    return G_SOURCE_REMOVE;
}

static void
on_shutdown(GApplication *app, gpointer data)
{
    save_state(A);
}

static void
mpris_cmd(const char *cmd, const char *sarg, gint64 iarg, gpointer data)
{
    ScApp *a = data;

    if (g_strcmp0(cmd, "Next") == 0)
        sc_app_next(a);
    else if (g_strcmp0(cmd, "Previous") == 0)
        sc_app_prev(a);
    else if (g_strcmp0(cmd, "Play") == 0)
        sc_app_play(a);
    else if (g_strcmp0(cmd, "Pause") == 0)
        sc_app_pause(a);
    else if (g_strcmp0(cmd, "PlayPause") == 0)
        sc_app_toggle(a);
    else if (g_strcmp0(cmd, "Stop") == 0)
        sc_app_stop(a);
    else if (g_strcmp0(cmd, "Seek") == 0)
        sc_app_seek_relative(a, iarg);
    else if (g_strcmp0(cmd, "SetPosition") == 0)
        sc_app_seek(a, iarg);
    else if (g_strcmp0(cmd, "OpenUri") == 0)
        sc_app_open_uri(a, sarg);
    else if (g_strcmp0(cmd, "SetVolume") == 0)
        sc_app_set_volume(a, CLAMP((double) iarg / 1000.0, 0.0, 1.0));
    else if (g_strcmp0(cmd, "SetShuffle") == 0) {
        if (a->config) {
            a->config->shuffle = (g_strcmp0(sarg, "1") == 0);
            if (a->config->shuffle)
                sc_playlist_shuffle(a->playlist);
            sc_ui_refresh_playlist(a);
            sc_config_save(a->config);
        }
    } else if (g_strcmp0(cmd, "SetLoopStatus") == 0) {
        if (a->config) {
            a->config->repeat = (g_strcmp0(sarg, "Playlist") == 0 ||
                                 g_strcmp0(sarg, "Track") == 0);
            sc_config_save(a->config);
        }
    } else {
        sc_log("未处理的 MPRIS 命令: %s", cmd);
    }
}

/* ------------------------------------------------------------ 应用生命周期 -- */
static void
on_startup(GApplication *app, gpointer data)
{
    ScApp *a;
    GError *err = NULL;

    sc_log_init(o_debug);
    sc_log("SCMusic %s 启动", SCM_VERSION);

    a = g_new0(ScApp, 1);
    a->app = app;
    a->current_index = -1;
    A = a;

    a->config = sc_config_load();

    a->player = sc_player_new();
    if (!sc_player_init(a->player, &err)) {
        sc_log("播放器初始化失败: %s", err ? err->message : "?");
        g_clear_error(&err);
    }
    sc_player_set_volume(a->player, a->config->volume);
    sc_player_set_callbacks(a->player, on_track, on_state, on_pos, on_vol,
                            on_err, on_eos, a);

    a->playlist = sc_playlist_new();

    a->library = sc_library_new();
    if (!sc_library_open(a->library, &err)) {
        sc_log("媒体库打开失败: %s", err ? err->message : "?");
        g_clear_error(&err);
    }

    a->mpris = sc_mpris_new(app, a->player);
    sc_mpris_set_handler(a->mpris, mpris_cmd, a);

    sc_notify_init();

    /* 没有窗口时（--hidden 或只跑媒体键命令）GtkApplication 会立刻结束，
     * 必须持有引用让它常驻后台，直到显式 --quit / MPRIS Quit。 */
    g_application_hold(app);

    /* 恢复上次的播放列表与曲目 */
    if (a->config->playlist_file && g_file_test(a->config->playlist_file, G_FILE_TEST_IS_REGULAR)) {
        GError *e = NULL;
        sc_playlist_import(a->playlist, a->config->playlist_file, &e);
        g_clear_error(&e);
    }
    if (a->config->last_track) {
        int idx = sc_playlist_index_of(a->playlist, a->config->last_track);
        if (idx >= 0) {
            load_track(a, idx, FALSE);
            if (a->config->last_position > 0)
                g_timeout_add(1200, restore_position_cb, a);
        }
    }
    update_caps(a);
}

static void
on_activate(GApplication *app, gpointer data)
{
    ScApp *a = A;

    if (!a->window) {
        sc_ui_build(a);
        sc_ui_refresh_playlist(a);
        sc_ui_refresh_library(a, NULL);
        if (sc_player_current(a->player))
            sc_ui_update_track(a, sc_player_current(a->player));
        sc_ui_update_state(a, sc_player_is_playing(a->player));
    }
    sc_ui_show(a);
}

static int
on_command_line(GApplication *app, GApplicationCommandLine *cl, gpointer data)
{
    ScApp *a = A;
    GOptionContext *ctx;
    GError *err = NULL;
    int argc = 0;
    char **argv = g_application_command_line_get_arguments(cl, &argc);
    gboolean control_only = FALSE;
    gboolean need_window = TRUE;

    ctx = g_option_context_new(_("[文件…] - ScienceLinux 音频播放器"));
    g_option_context_add_main_entries(ctx, entries, NULL);
    g_option_context_set_summary(ctx,
        _("示例：scmusic --play-pause   scmusic --next   scmusic ~/Music/a.flac"));
    reset_options();
    if (!g_option_context_parse(ctx, &argc, &argv, &err)) {
        g_application_command_line_print(cl, "%s\n", err ? err->message : _("参数错误"));
        g_clear_error(&err);
        g_option_context_free(ctx);
        g_application_command_line_set_exit_status(cl, 1);
        return 1;
    }
    g_option_context_free(ctx);

    if (o_version) {
        g_application_command_line_print(cl, "SCMusic %s\n", SCM_VERSION);
        g_application_command_line_set_exit_status(cl, 0);
        return 0;
    }
    if (o_debug)
        sc_log_init(TRUE);

    /* ---- 控制命令 ---- */
    if (o_quit) {
        /* 不能在 command-line 处理函数里直接退出：远程调用还等着应答。
         * 先返回让 GApplication 把应答发出去，再在空闲回调里退出。 */
        g_idle_add(quit_idle_cb, a);
        g_strfreev(argv);
        g_application_command_line_set_exit_status(cl, 0);
        return 0;
    }
    if (o_stop)       sc_app_stop(a);
    if (o_play)       sc_app_play(a);
    if (o_pause)      sc_app_pause(a);
    if (o_playpause)  sc_app_toggle(a);
    if (o_next)       sc_app_next(a);
    if (o_prev)       sc_app_prev(a);
    if (o_seek_fwd)   sc_app_seek_relative(a, 10000);
    if (o_seek_back)  sc_app_seek_relative(a, -10000);
    if (o_vol_up)     sc_app_volume_step(a, 0.05);
    if (o_vol_down)   sc_app_volume_step(a, -0.05);
    if (o_set_volume >= 0)
        sc_app_set_volume(a, CLAMP(o_set_volume / 100.0, 0.0, 1.0));

    control_only = (o_play || o_pause || o_playpause || o_stop || o_next || o_prev ||
                    o_seek_fwd || o_seek_back || o_vol_up || o_vol_down || o_set_volume >= 0);

    /* ---- 内容命令 ---- */
    if (o_play_file) {
        char *files[2] = { o_play_file, NULL };
        sc_app_add_files(a, files, TRUE);
        control_only = FALSE;
    }
    if (o_add) {
        sc_app_add_files(a, o_add, FALSE);
        control_only = FALSE;
    }
    if (o_add_folder) {
        sc_app_add_folder(a, o_add_folder);
        control_only = FALSE;
    }
    if (o_scan) {
        sc_app_scan_library(a, o_scan);
        control_only = FALSE;
    }
    if (o_import) {
        sc_app_import_playlist(a, o_import);
        control_only = FALSE;
    }
    if (o_export) {
        sc_app_export_playlist(a, o_export);
        control_only = FALSE;
    }

    /* 位置参数当作文件加入播放列表 */
    if (argc > 1) {
        sc_app_add_files(a, argv + 1, TRUE);
        control_only = FALSE;
    }

    if (o_hidden || control_only)
        need_window = FALSE;

    if (need_window)
        g_application_activate(app);

    g_strfreev(argv);
    g_application_command_line_set_exit_status(cl, 0);
    return 0;
}

int
main(int argc, char **argv)
{
    GtkApplication *app;
    int status;

    setlocale(LC_ALL, "");
    g_set_prgname("scmusic");
    bindtextdomain("scmusic", "/usr/share/locale");
    textdomain("scmusic");

    /* --version / --help 不需要显示环境，也不需要 GStreamer */
    for (int i = 1; i < argc; i++) {
        if (g_strcmp0(argv[i], "--version") == 0) {
            g_print("SCMusic %s\n", SCM_VERSION);
            return 0;
        }
        if (g_strcmp0(argv[i], "--help") == 0 || g_strcmp0(argv[i], "-h") == 0) {
            GOptionContext *ctx = g_option_context_new(_("[文件…] - ScienceLinux 音频播放器"));
            char *help;
            g_option_context_add_main_entries(ctx, entries, NULL);
            g_option_context_set_summary(ctx,
                _("示例：scmusic --play-pause   scmusic --next   scmusic ~/Music/a.flac"));
            help = g_option_context_get_help(ctx, TRUE, NULL);
            g_print("%s", help);
            g_free(help);
            g_option_context_free(ctx);
            return 0;
        }
    }

    gst_init(NULL, NULL);

    app = gtk_application_new(SCM_APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app, "startup", G_CALLBACK(on_startup), NULL);
    g_signal_connect(app, "shutdown", G_CALLBACK(on_shutdown), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
    g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), NULL);

    status = g_application_run(G_APPLICATION(app), argc, argv);

    if (A) {
        sc_mpris_free(A->mpris);
        sc_library_free(A->library);
        sc_playlist_free(A->playlist);
        sc_player_free(A->player);
        sc_config_free(A->config);
        g_free(A);
        A = NULL;
    }
    g_object_unref(app);
    return status;
}
