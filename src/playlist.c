/* SCMusic - 播放列表（内存队列 + M3U / PLS 导入导出） */
#include "scmusic.h"

#include <stdio.h>
#include <string.h>
#include <glib/gstdio.h>

struct ScPlaylist {
    GPtrArray *items;      /* ScTrack* */
};

ScPlaylist *
sc_playlist_new(void)
{
    ScPlaylist *pl = g_new0(ScPlaylist, 1);
    pl->items = g_ptr_array_new_with_free_func((GDestroyNotify) sc_track_free);
    return pl;
}

void
sc_playlist_free(ScPlaylist *pl)
{
    if (!pl)
        return;
    g_ptr_array_unref(pl->items);
    g_free(pl);
}

int
sc_playlist_size(ScPlaylist *pl)
{
    return pl ? (int) pl->items->len : 0;
}

ScTrack *
sc_playlist_get(ScPlaylist *pl, int idx)
{
    if (!pl || idx < 0 || idx >= (int) pl->items->len)
        return NULL;
    return g_ptr_array_index(pl->items, idx);
}

void
sc_playlist_add(ScPlaylist *pl, ScTrack *t)
{
    if (!pl || !t)
        return;
    g_ptr_array_add(pl->items, t);
}

void
sc_playlist_insert(ScPlaylist *pl, ScTrack *t, int pos)
{
    if (!pl || !t)
        return;
    if (pos < 0 || pos > (int) pl->items->len)
        pos = (int) pl->items->len;
    g_ptr_array_insert(pl->items, pos, t);
}

void
sc_playlist_remove(ScPlaylist *pl, int idx)
{
    if (!pl || idx < 0 || idx >= (int) pl->items->len)
        return;
    g_ptr_array_remove_index(pl->items, idx);
}

void
sc_playlist_clear(ScPlaylist *pl)
{
    if (!pl)
        return;
    g_ptr_array_set_size(pl->items, 0);
}

int
sc_playlist_index_of(ScPlaylist *pl, const char *path)
{
    if (!pl || !path)
        return -1;
    for (guint i = 0; i < pl->items->len; i++) {
        ScTrack *t = g_ptr_array_index(pl->items, i);
        if (t->path && g_strcmp0(t->path, path) == 0)
            return (int) i;
    }
    return -1;
}

void
sc_playlist_move(ScPlaylist *pl, int from, int to)
{
    ScTrack *t;
    if (!pl)
        return;
    if (from < 0 || from >= (int) pl->items->len)
        return;
    if (to < 0)
        to = 0;
    if (to >= (int) pl->items->len)
        to = (int) pl->items->len - 1;
    if (from == to)
        return;
    t = g_ptr_array_index(pl->items, from);
    g_ptr_array_set_size(pl->items, pl->items->len - 1);
    g_ptr_array_insert(pl->items, to, t);
}

void
sc_playlist_shuffle(ScPlaylist *pl)
{
    if (!pl || pl->items->len < 2)
        return;
    /* Fisher-Yates */
    for (guint i = pl->items->len - 1; i > 0; i--) {
        guint j = g_random_int_range(0, i + 1);
        gpointer a = g_ptr_array_index(pl->items, i);
        gpointer b = g_ptr_array_index(pl->items, j);
        g_ptr_array_index(pl->items, i) = b;
        g_ptr_array_index(pl->items, j) = a;
    }
}

/* ------------------------------------------------------ 从路径构造曲目 -- */
static ScTrack *
track_from_path(const char *path)
{
    ScTrack *t = sc_track_new();
    ScTags tags;

    sc_track_set_path(t, path);
    t->mtime = 0;

    if (sc_tags_read(path, &tags)) {
        t->title       = g_strdup(tags.title);
        t->artist      = g_strdup(tags.artist);
        t->album       = g_strdup(tags.album);
        t->genre       = g_strdup(tags.genre);
        t->track_no    = tags.track_no;
        t->year        = tags.year;
        t->duration_ms = tags.duration_ms;
        t->cover       = sc_cover_export(&tags, path);
        if (!t->cover)
            t->cover = sc_cover_find_local(path);
        sc_tags_clear(&tags);
    }
    return t;
}

/* 把播放列表里的相对路径解析成绝对路径 */
static char *
resolve_entry(const char *base_dir, const char *entry)
{
    char *decoded;
    char *abs;

    if (!entry || !*entry)
        return NULL;
    if (g_str_has_prefix(entry, "file://")) {
        decoded = g_filename_from_uri(entry, NULL, NULL);
        return decoded;
    }
    if (strstr(entry, "://"))
        return NULL;                    /* 暂不支持网络流 */

    decoded = g_strdup(entry);
    if (g_path_is_absolute(decoded))
        return decoded;

    abs = g_build_filename(base_dir, decoded, NULL);
    g_free(decoded);
    return abs;
}

/* ------------------------------------------------------------------ M3U -- */
gboolean
sc_playlist_load_m3u(ScPlaylist *pl, const char *file, GError **err)
{
    char *contents = NULL;
    gsize len = 0;
    GError *e = NULL;
    char **lines;
    char *base_dir;
    int added = 0;

    if (!pl || !file)
        return FALSE;
    if (!g_file_get_contents(file, &contents, &len, &e)) {
        g_propagate_error(err, e);
        return FALSE;
    }

    base_dir = g_path_get_dirname(file);
    lines = g_strsplit(contents, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char *line = g_strstrip(lines[i]);
        char *abs;
        if (!*line || line[0] == '#')
            continue;
        abs = resolve_entry(base_dir, line);
        if (!abs)
            continue;
        if (g_file_test(abs, G_FILE_TEST_IS_REGULAR) && sc_is_audio_file(abs)) {
            sc_playlist_add(pl, track_from_path(abs));
            added++;
        } else {
            sc_log("M3U 条目不可用，已跳过: %s", abs);
        }
        g_free(abs);
    }

    g_strfreev(lines);
    g_free(base_dir);
    g_free(contents);
    sc_log("M3U 导入 %s: %d 首", file, added);
    return TRUE;
}

gboolean
sc_playlist_save_m3u(ScPlaylist *pl, const char *file, GError **err)
{
    GString *out = g_string_new("#EXTM3U\n");
    GError *e = NULL;
    gboolean ok;

    if (!pl || !file)
        return FALSE;

    for (guint i = 0; i < pl->items->len; i++) {
        ScTrack *t = g_ptr_array_index(pl->items, i);
        char *title = sc_track_display_title(t);
        char *artist = sc_track_display_artist(t);
        gint64 sec = t->duration_ms / 1000;
        g_string_append_printf(out, "#EXTINF:%" G_GINT64_FORMAT ",%s - %s\n",
                               sec, artist, title);
        g_string_append_printf(out, "%s\n", t->path ? t->path : "");
        g_free(title);
        g_free(artist);
    }

    ok = g_file_set_contents(file, out->str, out->len, &e);
    if (!ok)
        g_propagate_error(err, e);
    g_string_free(out, TRUE);
    return ok;
}

/* ------------------------------------------------------------------ PLS -- */
gboolean
sc_playlist_load_pls(ScPlaylist *pl, const char *file, GError **err)
{
    GKeyFile *kf = g_key_file_new();
    GError *e = NULL;
    char *base_dir;
    gint n;
    int added = 0;

    if (!pl || !file)
        return FALSE;
    if (!g_key_file_load_from_file(kf, file, G_KEY_FILE_NONE, &e)) {
        g_propagate_error(err, e);
        g_key_file_free(kf);
        return FALSE;
    }

    base_dir = g_path_get_dirname(file);
    n = g_key_file_get_integer(kf, "playlist", "NumberOfEntries", NULL);
    if (n <= 0 || n > 100000)
        n = 100000;

    for (int i = 1; i <= n; i++) {
        char *key = g_strdup_printf("File%d", i);
        char *entry = g_key_file_get_string(kf, "playlist", key, NULL);
        char *abs;
        g_free(key);
        if (!entry)
            continue;
        abs = resolve_entry(base_dir, entry);
        g_free(entry);
        if (!abs)
            continue;
        if (g_file_test(abs, G_FILE_TEST_IS_REGULAR) && sc_is_audio_file(abs)) {
            sc_playlist_add(pl, track_from_path(abs));
            added++;
        } else {
            sc_log("PLS 条目不可用，已跳过: %s", abs);
        }
        g_free(abs);
    }

    g_free(base_dir);
    g_key_file_free(kf);
    sc_log("PLS 导入 %s: %d 首", file, added);
    return TRUE;
}

gboolean
sc_playlist_save_pls(ScPlaylist *pl, const char *file, GError **err)
{
    GKeyFile *kf = g_key_file_new();
    GError *e = NULL;
    gboolean ok;
    gsize len = 0;
    char *data;

    if (!pl || !file)
        return FALSE;

    g_key_file_set_integer(kf, "playlist", "Version", 2);
    for (guint i = 0; i < pl->items->len; i++) {
        ScTrack *t = g_ptr_array_index(pl->items, i);
        char *k_file = g_strdup_printf("File%d", i + 1);
        char *k_title = g_strdup_printf("Title%d", i + 1);
        char *k_len = g_strdup_printf("Length%d", i + 1);
        char *title = sc_track_display_title(t);
        char *artist = sc_track_display_artist(t);
        char *full = g_strdup_printf("%s - %s", artist, title);

        g_key_file_set_string(kf, "playlist", k_file, t->path ? t->path : "");
        g_key_file_set_string(kf, "playlist", k_title, full);
        g_key_file_set_integer(kf, "playlist", k_len, (int) (t->duration_ms / 1000));

        g_free(k_file);
        g_free(k_title);
        g_free(k_len);
        g_free(title);
        g_free(artist);
        g_free(full);
    }
    g_key_file_set_integer(kf, "playlist", "NumberOfEntries", (int) pl->items->len);

    data = g_key_file_to_data(kf, &len, &e);
    if (!data) {
        g_propagate_error(err, e);
        g_key_file_free(kf);
        return FALSE;
    }
    ok = g_file_set_contents(file, data, len, &e);
    if (!ok)
        g_propagate_error(err, e);
    g_free(data);
    g_key_file_free(kf);
    return ok;
}

int
sc_playlist_import(ScPlaylist *pl, const char *file, GError **err)
{
    char *low;
    gboolean ok;
    int before = sc_playlist_size(pl);

    if (!pl || !file)
        return -1;
    low = g_ascii_strdown(file, -1);
    if (g_str_has_suffix(low, ".pls"))
        ok = sc_playlist_load_pls(pl, file, err);
    else
        ok = sc_playlist_load_m3u(pl, file, err);
    g_free(low);

    if (!ok)
        return -1;
    return sc_playlist_size(pl) - before;
}
