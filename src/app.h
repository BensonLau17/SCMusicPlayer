/* SCMusic - 应用状态与内部接口（main.c 与 ui.c 共用） */
#ifndef SCMUSIC_APP_H
#define SCMUSIC_APP_H

#include "scmusic.h"
#include <gtk/gtk.h>

typedef struct {
    GApplication *app;
    ScPlayer     *player;
    ScPlaylist   *playlist;
    ScLibrary    *library;
    ScMpris      *mpris;
    ScConfig     *config;

    GtkWidget    *window;
    GtkWidget    *play_btn;
    GtkWidget    *seek_scale;
    GtkWidget    *pos_label;
    GtkWidget    *dur_label;
    GtkWidget    *vol_scale;
    GtkWidget    *status_label;
    GtkWidget    *search_entry;
    GtkWidget    *cover_image;
    GtkWidget    *title_label;
    GtkWidget    *playlist_view;
    GtkListStore *playlist_store;
    GtkWidget    *library_view;
    GtkListStore *library_store;

    int           current_index;
    gboolean      suppress_seek;
    gboolean      suppress_vol;
    gboolean      window_visible;
    gboolean      duration_synced;

    /* 进度条拖动：按下期间只记录位置，松开时才真正跳转。
     * flush seek 会让管线 PAUSED→PLAYING，逐个 value-changed 跳转会反复触发，
     * 既拖慢响应又让 on_state 误判为“开始播放”。 */
    gboolean      seek_dragging;
    gboolean      seek_pending;
    /* 跳转后的一段时间内抑制曲目通知（单调时钟，微秒）。 */
    gint64        seek_guard_us;
} ScApp;

/* ---- ui.c ---- */
void sc_ui_build(ScApp *a);
void sc_ui_show(ScApp *a);
void sc_ui_refresh_playlist(ScApp *a);
void sc_ui_refresh_library(ScApp *a, const char *search);
void sc_ui_update_track(ScApp *a, ScTrack *t);
void sc_ui_update_state(ScApp *a, gboolean playing);
void sc_ui_update_position(ScApp *a, gint64 pos_ms, gint64 dur_ms);
void sc_ui_update_position_labels(ScApp *a, gint64 pos_ms);
void sc_ui_set_status(ScApp *a, const char *msg);
void sc_ui_select_current(ScApp *a);

/* ---- main.c ---- */
void sc_app_play_index(ScApp *a, int idx);
void sc_app_next(ScApp *a);
void sc_app_prev(ScApp *a);
void sc_app_toggle(ScApp *a);
void sc_app_play(ScApp *a);
void sc_app_pause(ScApp *a);
void sc_app_stop(ScApp *a);
void sc_app_seek(ScApp *a, gint64 ms);
void sc_app_seek_relative(ScApp *a, gint64 delta_ms);
void sc_app_set_volume(ScApp *a, double v);
void sc_app_volume_step(ScApp *a, double delta);
void sc_app_add_files(ScApp *a, char **files, gboolean play_first);
void sc_app_add_folder(ScApp *a, const char *dir);
void sc_app_scan_library(ScApp *a, const char *dir);
void sc_app_import_playlist(ScApp *a, const char *file);
void sc_app_export_playlist(ScApp *a, const char *file);
void sc_app_open_uri(ScApp *a, const char *uri);
void sc_app_quit(ScApp *a);

#endif /* SCMUSIC_APP_H */
