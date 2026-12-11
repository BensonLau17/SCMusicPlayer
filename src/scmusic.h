/* SCMusic - ScienceLinux 音频播放器
 *
 * 技术栈：GTK3 + GLib/GIO / GStreamer playbin / TagLib / SQLite /
 *         libnotify / GApplication + D-Bus / MPRIS2
 */
#ifndef SCMUSIC_H
#define SCMUSIC_H

#include <glib.h>
#include <glib-object.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define SCM_VERSION      "1.0.0"
#define SCM_APP_ID       "org.sciencelinux.SCMusic"
#define SCM_MPRIS_NAME   "org.mpris.MediaPlayer2.scmusic"
#define SCM_MPRIS_PATH   "/org/mpris/MediaPlayer2"
#define SCM_DESKTOP_FILE "scmusic.desktop"

/* ------------------------------------------------------------------ 日志 -- */
void     sc_log_init(gboolean debug);
void     sc_log(const char *fmt, ...) G_GNUC_PRINTF(1, 2);
gboolean sc_log_debug_enabled(void);

/* ------------------------------------------------------------------ 路径 -- */
char *sc_config_dir(void);
char *sc_config_file(void);
char *sc_data_dir(void);
char *sc_cache_dir(void);
char *sc_log_file(void);
char *sc_library_db(void);
char *sc_cover_cache_dir(void);

/* ------------------------------------------------------------------ 曲目 -- */
typedef struct {
    gint64 id;
    char  *path;          /* 本地文件绝对路径 */
    char  *uri;           /* file:// URI */
    char  *title;
    char  *artist;
    char  *album;
    char  *genre;
    gint   track_no;
    gint   year;
    gint64 duration_ms;
    char  *cover;         /* 封面图片本地路径，可能为 NULL */
    gint64 mtime;
} ScTrack;

ScTrack *sc_track_new(void);
void     sc_track_free(ScTrack *t);
ScTrack *sc_track_copy(const ScTrack *t);
void     sc_track_set_path(ScTrack *t, const char *path);
char    *sc_track_display_title(const ScTrack *t);
char    *sc_track_display_artist(const ScTrack *t);
char    *sc_track_display_album(const ScTrack *t);

/* ------------------------------------------------- 标签读取（TagLib，C++） -- */
typedef struct {
    char          *title;
    char          *artist;
    char          *album;
    char          *genre;
    int            track_no;
    int            year;
    gint64         duration_ms;
    char          *cover_mime;
    unsigned char *cover_data;
    size_t         cover_size;
} ScTags;

gboolean sc_tags_read(const char *path, ScTags *out);
void     sc_tags_clear(ScTags *t);
/* 在曲目所在目录找 cover.jpg / folder.jpg / front.jpg（含大小写变体） */
char    *sc_cover_find_local(const char *track_path);
/* 把内嵌封面导出到缓存目录，返回路径（调用者 g_free）；没有内嵌封面返回 NULL */
char    *sc_cover_export(const ScTags *t, const char *track_path);
gboolean sc_is_audio_file(const char *path);

/* ---------------------------------------------------------------- 媒体库 -- */
typedef struct ScLibrary ScLibrary;

ScLibrary *sc_library_new(void);
void       sc_library_free(ScLibrary *lib);
gboolean   sc_library_open(ScLibrary *lib, GError **err);
void       sc_library_close(ScLibrary *lib);
gboolean   sc_library_add_file(ScLibrary *lib, const char *path, GError **err);
int        sc_library_scan_dir(ScLibrary *lib, const char *dir, GError **err);
GPtrArray *sc_library_query(ScLibrary *lib, const char *search, int limit);
GPtrArray *sc_library_all(ScLibrary *lib);
void       sc_library_remove_path(ScLibrary *lib, const char *path);
void       sc_library_update_duration(ScLibrary *lib, const char *path, gint64 duration_ms);
guint      sc_library_count(ScLibrary *lib);

/* -------------------------------------------------------------- 播放列表 -- */
typedef struct ScPlaylist ScPlaylist;

ScPlaylist *sc_playlist_new(void);
void        sc_playlist_free(ScPlaylist *pl);
void        sc_playlist_add(ScPlaylist *pl, ScTrack *t);          /* 接管所有权 */
void        sc_playlist_insert(ScPlaylist *pl, ScTrack *t, int pos);
void        sc_playlist_remove(ScPlaylist *pl, int idx);
void        sc_playlist_clear(ScPlaylist *pl);
int         sc_playlist_size(ScPlaylist *pl);
ScTrack    *sc_playlist_get(ScPlaylist *pl, int idx);              /* 借用 */
int         sc_playlist_index_of(ScPlaylist *pl, const char *path);
void        sc_playlist_move(ScPlaylist *pl, int from, int to);
void        sc_playlist_shuffle(ScPlaylist *pl);
gboolean    sc_playlist_load_m3u(ScPlaylist *pl, const char *file, GError **err);
gboolean    sc_playlist_save_m3u(ScPlaylist *pl, const char *file, GError **err);
gboolean    sc_playlist_load_pls(ScPlaylist *pl, const char *file, GError **err);
gboolean    sc_playlist_save_pls(ScPlaylist *pl, const char *file, GError **err);
int         sc_playlist_import(ScPlaylist *pl, const char *file, GError **err);

/* ---------------------------------------------------------------- 播放器 -- */
typedef struct ScPlayer ScPlayer;

typedef void (*ScPlayerTrackCb)(ScPlayer *p, ScTrack *t, gpointer data);
typedef void (*ScPlayerStateCb)(ScPlayer *p, gboolean playing, gpointer data);
typedef void (*ScPlayerPosCb)(ScPlayer *p, gint64 pos_ms, gint64 dur_ms, gpointer data);
typedef void (*ScPlayerVolCb)(ScPlayer *p, double vol, gpointer data);
typedef void (*ScPlayerErrorCb)(ScPlayer *p, const char *msg, gpointer data);
typedef void (*ScPlayerEosCb)(ScPlayer *p, gpointer data);

ScPlayer *sc_player_new(void);
gboolean  sc_player_init(ScPlayer *p, GError **err);
void      sc_player_free(ScPlayer *p);
void      sc_player_set_callbacks(ScPlayer *p,
                                  ScPlayerTrackCb on_track,
                                  ScPlayerStateCb on_state,
                                  ScPlayerPosCb   on_pos,
                                  ScPlayerVolCb   on_vol,
                                  ScPlayerErrorCb on_err,
                                  ScPlayerEosCb   on_eos,
                                  gpointer data);
void      sc_player_set_track(ScPlayer *p, ScTrack *t, gboolean autoplay);
void      sc_player_play(ScPlayer *p);
void      sc_player_pause(ScPlayer *p);
void      sc_player_stop(ScPlayer *p);
void      sc_player_toggle(ScPlayer *p);
void      sc_player_seek_ms(ScPlayer *p, gint64 ms);
void      sc_player_set_volume(ScPlayer *p, double vol);
double    sc_player_get_volume(ScPlayer *p);
gboolean  sc_player_is_playing(ScPlayer *p);
gint64    sc_player_position_ms(ScPlayer *p);
gint64    sc_player_duration_ms(ScPlayer *p);
ScTrack  *sc_player_current(ScPlayer *p);

/* ------------------------------------------------------------------ MPRIS -- */
typedef struct ScMpris ScMpris;
typedef void (*ScMprisCmdCb)(const char *cmd, const char *sarg, gint64 iarg, gpointer data);

ScMpris *sc_mpris_new(GApplication *app, ScPlayer *player);
void     sc_mpris_free(ScMpris *m);
void     sc_mpris_set_metadata(ScMpris *m, ScTrack *t);
void     sc_mpris_set_playback_status(ScMpris *m, gboolean playing);
void     sc_mpris_set_position(ScMpris *m, gint64 pos_ms);
void     sc_mpris_set_volume(ScMpris *m, double vol);
void     sc_mpris_set_capabilities(ScMpris *m, gboolean can_next, gboolean can_prev);
void     sc_mpris_set_handler(ScMpris *m, ScMprisCmdCb cb, gpointer data);
void     sc_mpris_emit_seeked(ScMpris *m, gint64 pos_ms);

/* ------------------------------------------------------------------ 通知 -- */
void sc_notify_init(void);
void sc_notify_track(ScTrack *t);
void sc_notify_message(const char *title, const char *body);

/* ------------------------------------------------------------------ 配置 -- */
typedef struct {
    double     volume;
    gboolean   repeat;
    gboolean   shuffle;
    char      *last_track;
    gint64     last_position;
    char      *playlist_file;
    int        win_width;
    int        win_height;
    GPtrArray *music_dirs;      /* char*，元素由 GPtrArray 拥有 */
} ScConfig;

ScConfig *sc_config_load(void);
gboolean  sc_config_save(ScConfig *c);
void      sc_config_free(ScConfig *c);

G_END_DECLS

#endif /* SCMUSIC_H */
