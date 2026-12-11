/* SCMusic - 本地媒体库（SQLite 索引） */
#include "scmusic.h"

#include <sqlite3.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <string.h>

struct ScLibrary {
    sqlite3 *db;
    char    *db_path;
};

static const char *SCHEMA =
    "PRAGMA journal_mode=WAL;"
    "PRAGMA synchronous=NORMAL;"
    "CREATE TABLE IF NOT EXISTS tracks ("
    "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  path TEXT NOT NULL UNIQUE,"
    "  title TEXT,"
    "  artist TEXT,"
    "  album TEXT,"
    "  genre TEXT,"
    "  track_no INTEGER DEFAULT 0,"
    "  year INTEGER DEFAULT 0,"
    "  duration_ms INTEGER DEFAULT 0,"
    "  cover TEXT,"
    "  mtime INTEGER DEFAULT 0,"
    "  added_at INTEGER DEFAULT 0"
    ");"
    "CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist);"
    "CREATE INDEX IF NOT EXISTS idx_tracks_album  ON tracks(album);"
    "CREATE INDEX IF NOT EXISTS idx_tracks_title  ON tracks(title);";

ScLibrary *
sc_library_new(void)
{
    ScLibrary *lib = g_new0(ScLibrary, 1);
    lib->db_path = sc_library_db();
    return lib;
}

void
sc_library_close(ScLibrary *lib)
{
    if (lib && lib->db) {
        sqlite3_close(lib->db);
        lib->db = NULL;
    }
}

void
sc_library_free(ScLibrary *lib)
{
    if (!lib)
        return;
    sc_library_close(lib);
    g_free(lib->db_path);
    g_free(lib);
}

gboolean
sc_library_open(ScLibrary *lib, GError **err)
{
    char *errmsg = NULL;
    int rc;

    if (!lib)
        return FALSE;
    if (lib->db)
        return TRUE;

    rc = sqlite3_open_v2(lib->db_path, &lib->db,
                         SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    if (rc != SQLITE_OK) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                    "无法打开媒体库 %s: %s", lib->db_path,
                    lib->db ? sqlite3_errmsg(lib->db) : "?");
        if (lib->db) {
            sqlite3_close(lib->db);
            lib->db = NULL;
        }
        return FALSE;
    }
    sqlite3_busy_timeout(lib->db, 5000);

    rc = sqlite3_exec(lib->db, SCHEMA, NULL, NULL, &errmsg);
    if (rc != SQLITE_OK) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                    "初始化媒体库失败: %s", errmsg ? errmsg : "?");
        sqlite3_free(errmsg);
        sqlite3_close(lib->db);
        lib->db = NULL;
        return FALSE;
    }
    sc_log("媒体库已打开: %s", lib->db_path);
    return TRUE;
}

static ScTrack *
track_from_stmt(sqlite3_stmt *st)
{
    ScTrack *t = sc_track_new();
    const char *path = (const char *) sqlite3_column_text(st, 1);

    t->id          = sqlite3_column_int64(st, 0);
    sc_track_set_path(t, path);
    t->title       = g_strdup((const char *) sqlite3_column_text(st, 2));
    t->artist      = g_strdup((const char *) sqlite3_column_text(st, 3));
    t->album       = g_strdup((const char *) sqlite3_column_text(st, 4));
    t->genre       = g_strdup((const char *) sqlite3_column_text(st, 5));
    t->track_no    = sqlite3_column_int(st, 6);
    t->year        = sqlite3_column_int(st, 7);
    t->duration_ms = sqlite3_column_int64(st, 8);
    t->cover       = g_strdup((const char *) sqlite3_column_text(st, 9));
    t->mtime       = sqlite3_column_int64(st, 10);
    return t;
}

#define SELECT_COLS \
    "SELECT id,path,title,artist,album,genre,track_no,year,duration_ms,cover,mtime FROM tracks "

static GPtrArray *
query_exec(ScLibrary *lib, const char *sql, const char *arg, int limit)
{
    GPtrArray *arr = g_ptr_array_new_with_free_func((GDestroyNotify) sc_track_free);
    sqlite3_stmt *st = NULL;

    if (!lib->db)
        return arr;
    if (sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL) != SQLITE_OK) {
        sc_log("SQL 准备失败: %s", sqlite3_errmsg(lib->db));
        return arr;
    }
    int idx = 1;
    if (arg) {
        char *like = g_strdup_printf("%%%s%%", arg);
        sqlite3_bind_text(st, idx++, like, -1, g_free);
    }
    if (limit > 0)
        sqlite3_bind_int(st, idx++, limit);

    while (sqlite3_step(st) == SQLITE_ROW)
        g_ptr_array_add(arr, track_from_stmt(st));

    sqlite3_finalize(st);
    return arr;
}

GPtrArray *
sc_library_all(ScLibrary *lib)
{
    return query_exec(lib, SELECT_COLS "ORDER BY artist COLLATE NOCASE,"
                                      " album COLLATE NOCASE, track_no, title COLLATE NOCASE",
                      NULL, 0);
}

GPtrArray *
sc_library_query(ScLibrary *lib, const char *search, int limit)
{
    if (!search || !*search)
        return sc_library_all(lib);
    return query_exec(lib,
                      SELECT_COLS
                      "WHERE title LIKE ?1 OR artist LIKE ?1 OR album LIKE ?1 "
                      "   OR genre LIKE ?1 OR path LIKE ?1 "
                      "ORDER BY artist COLLATE NOCASE, album COLLATE NOCASE, track_no, title COLLATE NOCASE "
                      "LIMIT ?2",
                      search, limit > 0 ? limit : 2000);
}

guint
sc_library_count(ScLibrary *lib)
{
    sqlite3_stmt *st = NULL;
    guint n = 0;

    if (!lib->db)
        return 0;
    if (sqlite3_prepare_v2(lib->db, "SELECT COUNT(*) FROM tracks", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW)
            n = (guint) sqlite3_column_int(st, 0);
    }
    if (st)
        sqlite3_finalize(st);
    return n;
}

void
sc_library_remove_path(ScLibrary *lib, const char *path)
{
    sqlite3_stmt *st = NULL;
    if (!lib->db || !path)
        return;
    if (sqlite3_prepare_v2(lib->db, "DELETE FROM tracks WHERE path=?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, path, -1, SQLITE_TRANSIENT);
        sqlite3_step(st);
    }
    if (st)
        sqlite3_finalize(st);
}

void
sc_library_update_duration(ScLibrary *lib, const char *path, gint64 duration_ms)
{
    sqlite3_stmt *st = NULL;

    if (!lib->db || !path || duration_ms <= 0)
        return;
    if (sqlite3_prepare_v2(lib->db,
                           "UPDATE tracks SET duration_ms=?2 WHERE path=?1",
                           -1, &st, NULL) != SQLITE_OK)
        return;
    sqlite3_bind_text(st, 1, path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, duration_ms);
    sqlite3_step(st);
    sqlite3_finalize(st);
}

static gint64
file_mtime(const char *path)
{
    GStatBuf sb;
    if (g_stat(path, &sb) != 0)
        return 0;
    return (gint64) sb.st_mtime;
}

static gboolean
needs_update(ScLibrary *lib, const char *path, gint64 mtime)
{
    sqlite3_stmt *st = NULL;
    gboolean need = TRUE;

    if (!lib->db)
        return TRUE;
    if (sqlite3_prepare_v2(lib->db, "SELECT mtime FROM tracks WHERE path=?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, path, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) {
            gint64 old = sqlite3_column_int64(st, 0);
            need = (old != mtime);
        }
    }
    if (st)
        sqlite3_finalize(st);
    return need;
}

gboolean
sc_library_add_file(ScLibrary *lib, const char *path, GError **err)
{
    ScTags tags;
    sqlite3_stmt *st = NULL;
    gint64 mtime;
    char *cover = NULL;
    int rc;

    if (!lib || !lib->db || !path)
        return FALSE;
    if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_NOENT, "不是普通文件: %s", path);
        return FALSE;
    }

    mtime = file_mtime(path);
    if (!needs_update(lib, path, mtime))
        return TRUE;    /* 未变化，跳过 */

    if (!sc_tags_read(path, &tags)) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED, "无法读取标签: %s", path);
        return FALSE;
    }

    /* 封面优先级：内嵌 > 目录里的 cover/folder/front */
    cover = sc_cover_export(&tags, path);
    if (!cover)
        cover = sc_cover_find_local(path);

    const char *sql =
        "INSERT INTO tracks (path,title,artist,album,genre,track_no,year,"
        "                    duration_ms,cover,mtime,added_at)"
        " VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,strftime('%s','now'))"
        " ON CONFLICT(path) DO UPDATE SET"
        "  title=excluded.title, artist=excluded.artist, album=excluded.album,"
        "  genre=excluded.genre, track_no=excluded.track_no, year=excluded.year,"
        "  duration_ms=excluded.duration_ms, cover=excluded.cover, mtime=excluded.mtime";

    rc = sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                    "SQL 准备失败: %s", sqlite3_errmsg(lib->db));
        sc_tags_clear(&tags);
        g_free(cover);
        return FALSE;
    }

    sqlite3_bind_text(st, 1, path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, tags.title, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, tags.artist, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, tags.album, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, tags.genre, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 6, tags.track_no);
    sqlite3_bind_int(st, 7, tags.year);
    sqlite3_bind_int64(st, 8, tags.duration_ms);
    sqlite3_bind_text(st, 9, cover, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 10, mtime);

    rc = sqlite3_step(st);
    sqlite3_finalize(st);

    sc_tags_clear(&tags);
    g_free(cover);

    if (rc != SQLITE_DONE) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                    "写入媒体库失败: %s", sqlite3_errmsg(lib->db));
        return FALSE;
    }
    return TRUE;
}

typedef struct {
    ScLibrary *lib;
    int        added;
    int        failed;
} ScanCtx;

static void
scan_dir_recursive(ScanCtx *ctx, const char *dir)
{
    GDir *gd = g_dir_open(dir, 0, NULL);
    const char *name;

    if (!gd)
        return;
    while ((name = g_dir_read_name(gd))) {
        char *full;
        if (name[0] == '.')
            continue;
        full = g_build_filename(dir, name, NULL);
        if (g_file_test(full, G_FILE_TEST_IS_DIR)) {
            scan_dir_recursive(ctx, full);
        } else if (sc_is_audio_file(full)) {
            GError *err = NULL;
            if (sc_library_add_file(ctx->lib, full, &err))
                ctx->added++;
            else {
                ctx->failed++;
                sc_log("入库失败 %s: %s", full, err ? err->message : "?");
                g_clear_error(&err);
            }
        }
        g_free(full);
    }
    g_dir_close(gd);
}

int
sc_library_scan_dir(ScLibrary *lib, const char *dir, GError **err)
{
    ScanCtx ctx = { lib, 0, 0 };

    if (!lib || !lib->db) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_FAILED, "媒体库未打开");
        return -1;
    }
    if (!dir || !g_file_test(dir, G_FILE_TEST_IS_DIR)) {
        g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_NOENT, "目录不存在: %s", dir ? dir : "(null)");
        return -1;
    }

    sc_log("扫描目录: %s", dir);
    scan_dir_recursive(&ctx, dir);
    sc_log("扫描完成: 新增/更新 %d，失败 %d", ctx.added, ctx.failed);
    return ctx.added;
}
