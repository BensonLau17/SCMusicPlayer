/* SCMusic - 公共工具：日志、路径、配置 */
#include "scmusic.h"

#include <glib/gi18n.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ------------------------------------------------------------------ 日志 -- */
static FILE    *log_fp;
static gboolean log_debug;

void
sc_log_init(gboolean debug)
{
    char *dir;
    log_debug = debug;

    dir = sc_cache_dir();
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);

    if (!log_fp) {
        char *path = sc_log_file();
        log_fp = fopen(path, "a");
        if (log_fp) {
            setvbuf(log_fp, NULL, _IOLBF, 0);
            fprintf(log_fp, "\n==== SCMusic 启动 %s ====\n", g_date_time_format(g_date_time_new_now_local(), "%F %T"));
        }
        g_free(path);
    }
}

gboolean
sc_log_debug_enabled(void)
{
    return log_debug;
}

void
sc_log(const char *fmt, ...)
{
    va_list ap;
    char *msg;
    char *stamp;

    va_start(ap, fmt);
    msg = g_strdup_vprintf(fmt, ap);
    va_end(ap);

    stamp = g_date_time_format(g_date_time_new_now_local(), "%H:%M:%S");
    if (log_fp) {
        fprintf(log_fp, "[%s] %s\n", stamp, msg);
        fflush(log_fp);
    }
    if (log_debug)
        g_printerr("[scmusic %s] %s\n", stamp, msg);
    g_free(stamp);
    g_free(msg);
}

/* ------------------------------------------------------------------ 路径 -- */
static char *
ensure_dir(const char *base, const char *sub)
{
    char *dir = sub ? g_build_filename(base, sub, NULL) : g_strdup(base);
    g_mkdir_with_parents(dir, 0755);
    return dir;
}

char *
sc_config_dir(void)
{
    return ensure_dir(g_get_user_config_dir(), "scmusic");
}

char *
sc_config_file(void)
{
    char *dir = sc_config_dir();
    char *f = g_build_filename(dir, "config.ini", NULL);
    g_free(dir);
    return f;
}

char *
sc_data_dir(void)
{
    return ensure_dir(g_get_user_data_dir(), "scmusic");
}

char *
sc_cache_dir(void)
{
    return ensure_dir(g_get_user_cache_dir(), "scmusic");
}

char *
sc_cover_cache_dir(void)
{
    char *base = sc_cache_dir();
    char *d = ensure_dir(base, "covers");
    g_free(base);
    return d;
}

char *
sc_log_file(void)
{
    char *dir = sc_cache_dir();
    char *f = g_build_filename(dir, "scmusic.log", NULL);
    g_free(dir);
    return f;
}

char *
sc_library_db(void)
{
    char *dir = sc_data_dir();
    char *f = g_build_filename(dir, "library.db", NULL);
    g_free(dir);
    return f;
}

/* ------------------------------------------------------------------ 曲目 -- */
ScTrack *
sc_track_new(void)
{
    ScTrack *t = g_new0(ScTrack, 1);
    return t;
}

void
sc_track_free(ScTrack *t)
{
    if (!t)
        return;
    g_free(t->path);
    g_free(t->uri);
    g_free(t->title);
    g_free(t->artist);
    g_free(t->album);
    g_free(t->genre);
    g_free(t->cover);
    g_free(t);
}

ScTrack *
sc_track_copy(const ScTrack *t)
{
    ScTrack *n;
    if (!t)
        return NULL;
    n = sc_track_new();
    n->id          = t->id;
    n->path        = g_strdup(t->path);
    n->uri         = g_strdup(t->uri);
    n->title       = g_strdup(t->title);
    n->artist      = g_strdup(t->artist);
    n->album       = g_strdup(t->album);
    n->genre       = g_strdup(t->genre);
    n->track_no    = t->track_no;
    n->year        = t->year;
    n->duration_ms = t->duration_ms;
    n->cover       = g_strdup(t->cover);
    n->mtime       = t->mtime;
    return n;
}

void
sc_track_set_path(ScTrack *t, const char *path)
{
    g_free(t->path);
    g_free(t->uri);
    t->path = g_strdup(path);
    t->uri  = path ? g_filename_to_uri(path, NULL, NULL) : NULL;
}

static char *
basename_no_ext(const char *path)
{
    char *base = g_path_get_basename(path);
    char *dot = strrchr(base, '.');
    char *out;
    if (dot && dot != base)
        out = g_strndup(base, dot - base);
    else
        out = g_strdup(base);
    g_free(base);
    return out;
}

char *
sc_track_display_title(const ScTrack *t)
{
    if (!t)
        return g_strdup("");
    if (t->title && *t->title)
        return g_strdup(t->title);
    if (t->path)
        return basename_no_ext(t->path);
    return g_strdup("");
}

char *
sc_track_display_artist(const ScTrack *t)
{
    if (t && t->artist && *t->artist)
        return g_strdup(t->artist);
    return g_strdup(_("未知艺术家"));
}

char *
sc_track_display_album(const ScTrack *t)
{
    if (t && t->album && *t->album)
        return g_strdup(t->album);
    return g_strdup(_("未知专辑"));
}

/* ------------------------------------------------------------------ 配置 -- */
ScConfig *
sc_config_load(void)
{
    ScConfig *c = g_new0(ScConfig, 1);
    GKeyFile *kf = g_key_file_new();
    char *file = sc_config_file();
    GError *err = NULL;

    c->volume        = 0.8;
    c->repeat        = FALSE;
    c->shuffle       = FALSE;
    c->last_position = 0;
    c->win_width     = 900;
    c->win_height    = 620;
    c->music_dirs    = g_ptr_array_new_with_free_func(g_free);

    if (g_key_file_load_from_file(kf, file, G_KEY_FILE_NONE, &err)) {
        GError *e2 = NULL;
        double v = g_key_file_get_double(kf, "player", "volume", &e2);
        if (!e2) c->volume = CLAMP(v, 0.0, 1.0);
        g_clear_error(&e2);

        c->repeat  = g_key_file_get_boolean(kf, "player", "repeat", &e2);
        g_clear_error(&e2);
        c->shuffle = g_key_file_get_boolean(kf, "player", "shuffle", &e2);
        g_clear_error(&e2);

        c->last_track = g_key_file_get_string(kf, "state", "last_track", &e2);
        g_clear_error(&e2);
        c->last_position = g_key_file_get_int64(kf, "state", "last_position", &e2);
        g_clear_error(&e2);
        c->playlist_file = g_key_file_get_string(kf, "state", "playlist_file", &e2);
        g_clear_error(&e2);

        int w = g_key_file_get_integer(kf, "window", "width", &e2);
        if (!e2 && w > 200) c->win_width = w;
        g_clear_error(&e2);
        int h = g_key_file_get_integer(kf, "window", "height", &e2);
        if (!e2 && h > 200) c->win_height = h;
        g_clear_error(&e2);

        gsize n = 0;
        char **dirs = g_key_file_get_string_list(kf, "library", "music_dirs", &n, &e2);
        if (dirs) {
            for (gsize i = 0; i < n; i++)
                g_ptr_array_add(c->music_dirs, g_strdup(dirs[i]));
            g_strfreev(dirs);
        }
        g_clear_error(&e2);
    } else {
        g_clear_error(&err);
        /* 首次运行：默认音乐目录 */
        const char *music = g_get_user_special_dir(G_USER_DIRECTORY_MUSIC);
        if (music && *music)
            g_ptr_array_add(c->music_dirs, g_strdup(music));
    }

    g_key_file_free(kf);
    g_free(file);
    return c;
}

gboolean
sc_config_save(ScConfig *c)
{
    GKeyFile *kf = g_key_file_new();
    char *file = sc_config_file();
    char *data;
    gsize len = 0;
    GError *err = NULL;
    gboolean ok;

    g_key_file_set_double(kf, "player", "volume", c->volume);
    g_key_file_set_boolean(kf, "player", "repeat", c->repeat);
    g_key_file_set_boolean(kf, "player", "shuffle", c->shuffle);
    if (c->last_track)
        g_key_file_set_string(kf, "state", "last_track", c->last_track);
    g_key_file_set_int64(kf, "state", "last_position", c->last_position);
    if (c->playlist_file)
        g_key_file_set_string(kf, "state", "playlist_file", c->playlist_file);
    g_key_file_set_integer(kf, "window", "width", c->win_width);
    g_key_file_set_integer(kf, "window", "height", c->win_height);

    if (c->music_dirs && c->music_dirs->len > 0) {
        char **dirs = g_new0(char *, c->music_dirs->len + 1);
        for (guint i = 0; i < c->music_dirs->len; i++)
            dirs[i] = g_ptr_array_index(c->music_dirs, i);
        g_key_file_set_string_list(kf, "library", "music_dirs",
                                   (const char * const *)dirs, c->music_dirs->len);
        g_free(dirs);
    }

    data = g_key_file_to_data(kf, &len, &err);
    ok = (data != NULL) && g_file_set_contents(file, data, len, &err);
    if (!ok && err) {
        sc_log("保存配置失败: %s", err->message);
        g_clear_error(&err);
    }
    g_free(data);
    g_key_file_free(kf);
    g_free(file);
    return ok;
}

void
sc_config_free(ScConfig *c)
{
    if (!c)
        return;
    g_free(c->last_track);
    g_free(c->playlist_file);
    if (c->music_dirs)
        g_ptr_array_unref(c->music_dirs);
    g_free(c);
}
