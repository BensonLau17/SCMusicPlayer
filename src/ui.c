/* SCMusic - GTK3 界面 */
#include "app.h"

#include <glib/gi18n.h>
#include <string.h>

/* ------------------------------------------------------------ 工具函数 -- */
static char *
fmt_time(gint64 ms)
{
    gint64 total = ms / 1000;
    gint64 h = total / 3600;
    gint64 m = (total % 3600) / 60;
    gint64 s = total % 60;

    if (ms < 0)
        return g_strdup("--:--");
    if (h > 0)
        return g_strdup_printf("%" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT,
                               h, m, s);
    return g_strdup_printf("%02" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT, m, s);
}

static void
set_label_text(GtkWidget *w, const char *text)
{
    if (w)
        gtk_label_set_text(GTK_LABEL(w), text ? text : "");
}

/* --------------------------------------------------------- 播放列表视图 -- */
enum {
    PL_COL_TITLE,
    PL_COL_ARTIST,
    PL_COL_ALBUM,
    PL_COL_DUR,
    PL_COL_INDEX,
    PL_N_COLS
};

static void
playlist_row_activated(GtkTreeView *view, GtkTreePath *path,
                       GtkTreeViewColumn *col, gpointer data)
{
    ScApp *a = data;
    GtkTreeIter iter;
    gint idx = -1;

    if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(a->playlist_store), &iter, path))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(a->playlist_store), &iter, PL_COL_INDEX, &idx, -1);
    if (idx >= 0)
        sc_app_play_index(a, idx);
}

void
sc_ui_refresh_playlist(ScApp *a)
{
    GtkTreeIter iter;
    int n;

    if (!a->playlist_store)
        return;
    gtk_list_store_clear(a->playlist_store);
    n = sc_playlist_size(a->playlist);

    for (int i = 0; i < n; i++) {
        ScTrack *t = sc_playlist_get(a->playlist, i);
        char *title = sc_track_display_title(t);
        char *artist = sc_track_display_artist(t);
        char *album = sc_track_display_album(t);
        char *dur = fmt_time(t->duration_ms);

        gtk_list_store_append(a->playlist_store, &iter);
        gtk_list_store_set(a->playlist_store, &iter,
                           PL_COL_TITLE, title,
                           PL_COL_ARTIST, artist,
                           PL_COL_ALBUM, album,
                           PL_COL_DUR, dur,
                           PL_COL_INDEX, i,
                           -1);
        g_free(title);
        g_free(artist);
        g_free(album);
        g_free(dur);
    }

    char *msg = g_strdup_printf(_("播放列表：%d 首"), n);
    sc_ui_set_status(a, msg);
    g_free(msg);

    sc_ui_select_current(a);
}

void
sc_ui_select_current(ScApp *a)
{
    GtkTreePath *path;
    if (!a->playlist_view || a->current_index < 0)
        return;
    path = gtk_tree_path_new_from_indices(a->current_index, -1);
    gtk_tree_view_set_cursor(GTK_TREE_VIEW(a->playlist_view), path, NULL, FALSE);
    gtk_tree_path_free(path);
}

/* ----------------------------------------------------------- 媒体库视图 -- */
enum {
    LB_COL_TITLE,
    LB_COL_ARTIST,
    LB_COL_ALBUM,
    LB_COL_DUR,
    LB_COL_PATH,
    LB_N_COLS
};

void
sc_ui_refresh_library(ScApp *a, const char *search)
{
    GtkTreeIter iter;
    GPtrArray *arr;

    if (!a->library_store)
        return;
    gtk_list_store_clear(a->library_store);

    arr = sc_library_query(a->library, search, 2000);
    for (guint i = 0; i < arr->len; i++) {
        ScTrack *t = g_ptr_array_index(arr, i);
        char *title = sc_track_display_title(t);
        char *artist = sc_track_display_artist(t);
        char *album = sc_track_display_album(t);
        char *dur = fmt_time(t->duration_ms);

        gtk_list_store_append(a->library_store, &iter);
        gtk_list_store_set(a->library_store, &iter,
                           LB_COL_TITLE, title,
                           LB_COL_ARTIST, artist,
                           LB_COL_ALBUM, album,
                           LB_COL_DUR, dur,
                           LB_COL_PATH, t->path ? t->path : "",
                           -1);
        g_free(title);
        g_free(artist);
        g_free(album);
        g_free(dur);
    }

    char *msg = g_strdup_printf(_("媒体库：%u 首（当前显示 %u 首）"),
                                sc_library_count(a->library), arr->len);
    sc_ui_set_status(a, msg);
    g_free(msg);
    g_ptr_array_unref(arr);
}

static void
library_row_activated(GtkTreeView *view, GtkTreePath *path,
                      GtkTreeViewColumn *col, gpointer data)
{
    ScApp *a = data;
    GtkTreeIter iter;
    char *p = NULL;

    if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(a->library_store), &iter, path))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(a->library_store), &iter, LB_COL_PATH, &p, -1);
    if (p && *p) {
        char *files[] = { p, NULL };
        sc_app_add_files(a, files, TRUE);
    }
    g_free(p);
}

static void
on_search_changed(GtkSearchEntry *entry, gpointer data)
{
    ScApp *a = data;
    const char *text = gtk_entry_get_text(GTK_ENTRY(entry));
    sc_ui_refresh_library(a, text);
}

/* ------------------------------------------------------- 播放控制回调 -- */
static void
on_play_clicked(GtkButton *btn, gpointer data)
{
    sc_app_toggle((ScApp *) data);
}

static void
on_next_clicked(GtkButton *btn, gpointer data)
{
    sc_app_next((ScApp *) data);
}

static void
on_prev_clicked(GtkButton *btn, gpointer data)
{
    sc_app_prev((ScApp *) data);
}

static void
on_stop_clicked(GtkButton *btn, gpointer data)
{
    sc_app_stop((ScApp *) data);
}

static void
on_seek_changed(GtkRange *range, gpointer data)
{
    ScApp *a = data;
    if (a->suppress_seek)
        return;
    if (a->seek_dragging) {
        /* 拖动中只更新位置读数，松开时再跳转。 */
        a->seek_pending = TRUE;
        sc_ui_update_position_labels(a, (gint64) gtk_range_get_value(range));
        return;
    }
    sc_app_seek(a, (gint64) gtk_range_get_value(range));
}

/* 按下进度条：进入拖动态。不拦截事件，让 GtkScale 照常处理。 */
static gboolean
on_seek_button_press(GtkWidget *w, GdkEventButton *ev, gpointer data)
{
    ScApp *a = data;
    a->seek_dragging = TRUE;
    a->seek_pending = FALSE;
    return FALSE;
}

/* 松开进度条：此时才真正跳转。 */
static gboolean
on_seek_button_release(GtkWidget *w, GdkEventButton *ev, gpointer data)
{
    ScApp *a = data;
    a->seek_dragging = FALSE;
    if (a->seek_pending && a->seek_scale) {
        a->seek_pending = FALSE;
        sc_app_seek(a, (gint64) gtk_range_get_value(GTK_RANGE(a->seek_scale)));
    }
    return FALSE;
}

static void
on_vol_changed(GtkRange *range, gpointer data)
{
    ScApp *a = data;
    if (a->suppress_vol)
        return;
    sc_app_set_volume(a, gtk_range_get_value(range) / 100.0);
}

/* -------------------------------------------------------------- 菜单 -- */
static void
menu_open_files(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("打开音频文件"), GTK_WINDOW(a->window),
        GTK_FILE_CHOOSER_ACTION_OPEN, _("_取消"), GTK_RESPONSE_CANCEL,
        _("_打开"), GTK_RESPONSE_ACCEPT, NULL);
    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, _("音频文件"));
    gtk_file_filter_add_pattern(flt, "*.mp3");
    gtk_file_filter_add_pattern(flt, "*.flac");
    gtk_file_filter_add_pattern(flt, "*.ogg");
    gtk_file_filter_add_pattern(flt, "*.opus");
    gtk_file_filter_add_pattern(flt, "*.m4a");
    gtk_file_filter_add_pattern(flt, "*.wav");
    gtk_file_filter_add_pattern(flt, "*.wma");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), flt);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dlg), TRUE);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        GSList *list = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dlg));
        GPtrArray *arr = g_ptr_array_new();
        for (GSList *l = list; l; l = l->next)
            g_ptr_array_add(arr, l->data);
        g_ptr_array_add(arr, NULL);
        sc_app_add_files(a, (char **) arr->pdata, TRUE);
        g_ptr_array_free(arr, TRUE);
        g_slist_free_full(list, g_free);
    }
    gtk_widget_destroy(dlg);
}

static void
menu_open_folder(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("打开文件夹"), GTK_WINDOW(a->window),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, _("_取消"), GTK_RESPONSE_CANCEL,
        _("_打开"), GTK_RESPONSE_ACCEPT, NULL);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *dir = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (dir) {
            sc_app_add_folder(a, dir);
            g_free(dir);
        }
    }
    gtk_widget_destroy(dlg);
}

static void
menu_import_playlist(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("导入播放列表"), GTK_WINDOW(a->window),
        GTK_FILE_CHOOSER_ACTION_OPEN, _("_取消"), GTK_RESPONSE_CANCEL,
        _("_导入"), GTK_RESPONSE_ACCEPT, NULL);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (f) {
            sc_app_import_playlist(a, f);
            g_free(f);
        }
    }
    gtk_widget_destroy(dlg);
}

static void
menu_export_playlist(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("导出播放列表"), GTK_WINDOW(a->window),
        GTK_FILE_CHOOSER_ACTION_SAVE, _("_取消"), GTK_RESPONSE_CANCEL,
        _("_导出"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), "playlist.m3u");

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (f) {
            sc_app_export_playlist(a, f);
            g_free(f);
        }
    }
    gtk_widget_destroy(dlg);
}

static void
menu_scan_library(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("选择要扫描的目录"), GTK_WINDOW(a->window),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, _("_取消"), GTK_RESPONSE_CANCEL,
        _("_扫描"), GTK_RESPONSE_ACCEPT, NULL);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *dir = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (dir) {
            sc_app_scan_library(a, dir);
            g_free(dir);
        }
    }
    gtk_widget_destroy(dlg);
}

static void
menu_rescan_all(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    if (!a->config || !a->config->music_dirs || a->config->music_dirs->len == 0) {
        sc_ui_set_status(a, _("未配置音乐目录"));
        return;
    }
    for (guint i = 0; i < a->config->music_dirs->len; i++) {
        const char *dir = g_ptr_array_index(a->config->music_dirs, i);
        sc_app_scan_library(a, dir);
    }
}

static void
menu_clear_playlist(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    sc_playlist_clear(a->playlist);
    a->current_index = -1;
    sc_player_stop(a->player);
    sc_ui_refresh_playlist(a);
}

static void
menu_toggle_shuffle(GtkCheckMenuItem *item, gpointer data)
{
    ScApp *a = data;
    a->config->shuffle = gtk_check_menu_item_get_active(item);
    if (a->config->shuffle)
        sc_playlist_shuffle(a->playlist);
    sc_ui_refresh_playlist(a);
    sc_config_save(a->config);
}

static void
menu_toggle_repeat(GtkCheckMenuItem *item, gpointer data)
{
    ScApp *a = data;
    a->config->repeat = gtk_check_menu_item_get_active(item);
    sc_config_save(a->config);
}

/* 关于对话框：与 SCFileManager、PaperViewer 的「关于」内容保持一致。 */
static void
menu_about(GtkWidget *w, gpointer data)
{
    ScApp *a = data;
    GtkWidget *dlg;
    const char *authors[] = { "刘皓宇 <bensonliu@hnu.edu.cn>", NULL };

    dlg = gtk_about_dialog_new();
    gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dlg), "SCMusic");
    gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dlg), SCM_VERSION);
    gtk_about_dialog_set_comments(
        GTK_ABOUT_DIALOG(dlg),
        _("ScienceLinux 的音频播放器。基于 GTK3 与 GStreamer 编写，"
          "支持播放列表、媒体库、MPRIS2 与桌面通知。"));
    gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dlg), authors);
    gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dlg), GTK_LICENSE_MIT_X11);
    gtk_about_dialog_set_website(
        GTK_ABOUT_DIALOG(dlg), "https://github.com/BensonLau17/SCMusicPlayer");
    gtk_about_dialog_set_website_label(GTK_ABOUT_DIALOG(dlg), _("项目主页"));
    gtk_about_dialog_set_logo_icon_name(GTK_ABOUT_DIALOG(dlg), "scmusic");
    if (a && a->window)
        gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(a->window));
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);

    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
}

static void
menu_quit(GtkWidget *w, gpointer data)
{
    sc_app_quit((ScApp *) data);
}

static GtkWidget *
add_menu_item(GtkWidget *menu, const char *label, GCallback cb, gpointer data)
{
    GtkWidget *item = gtk_menu_item_new_with_mnemonic(label);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    if (cb)
        g_signal_connect(item, "activate", cb, data);
    return item;
}

static GtkWidget *
add_check_item(GtkWidget *menu, const char *label, gboolean active,
               GCallback cb, gpointer data)
{
    GtkWidget *item = gtk_check_menu_item_new_with_mnemonic(label);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item), active);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    g_signal_connect(item, "toggled", cb, data);
    return item;
}

/* -------------------------------------------------------------- 构建 -- */
static void
add_text_column(GtkWidget *view, const char *title, int col, int expand)
{
    GtkCellRenderer *r = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(title, r, "text", col, NULL);
    gtk_tree_view_column_set_resizable(c, TRUE);
    gtk_tree_view_column_set_expand(c, expand);
    gtk_tree_view_append_column(GTK_TREE_VIEW(view), c);
}

static void
build_menubar(ScApp *a, GtkWidget *box)
{
    GtkWidget *bar = gtk_menu_bar_new();
    GtkWidget *m_file = gtk_menu_new();
    GtkWidget *m_play = gtk_menu_new();
    GtkWidget *m_lib = gtk_menu_new();
    GtkWidget *m_help = gtk_menu_new();

    add_menu_item(m_file, _("_打开文件…"), G_CALLBACK(menu_open_files), a);
    add_menu_item(m_file, _("打开文_件夹…"), G_CALLBACK(menu_open_folder), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m_file), gtk_separator_menu_item_new());
    add_menu_item(m_file, _("_导入播放列表…"), G_CALLBACK(menu_import_playlist), a);
    add_menu_item(m_file, _("_导出播放列表…"), G_CALLBACK(menu_export_playlist), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m_file), gtk_separator_menu_item_new());
    add_menu_item(m_file, _("清空播放列表"), G_CALLBACK(menu_clear_playlist), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m_file), gtk_separator_menu_item_new());
    add_menu_item(m_file, _("_退出"), G_CALLBACK(menu_quit), a);

    add_menu_item(m_play, _("_播放/暂停"), G_CALLBACK(on_play_clicked), a);
    add_menu_item(m_play, _("_停止"), G_CALLBACK(on_stop_clicked), a);
    add_menu_item(m_play, _("_上一曲"), G_CALLBACK(on_prev_clicked), a);
    add_menu_item(m_play, _("_下一曲"), G_CALLBACK(on_next_clicked), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m_play), gtk_separator_menu_item_new());
    add_check_item(m_play, _("_随机播放"), a->config ? a->config->shuffle : FALSE,
                   G_CALLBACK(menu_toggle_shuffle), a);
    add_check_item(m_play, _("_列表循环"), a->config ? a->config->repeat : FALSE,
                   G_CALLBACK(menu_toggle_repeat), a);

    add_menu_item(m_lib, _("_扫描目录…"), G_CALLBACK(menu_scan_library), a);
    add_menu_item(m_lib, _("_重新扫描全部"), G_CALLBACK(menu_rescan_all), a);

    GtkWidget *i1 = gtk_menu_item_new_with_mnemonic(_("_文件"));
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(i1), m_file);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), i1);
    GtkWidget *i2 = gtk_menu_item_new_with_mnemonic(_("_播放"));
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(i2), m_play);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), i2);
    GtkWidget *i3 = gtk_menu_item_new_with_mnemonic(_("_媒体库"));
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(i3), m_lib);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), i3);

    add_menu_item(m_help, _("_关于 SCMusic"), G_CALLBACK(menu_about), a);
    GtkWidget *i4 = gtk_menu_item_new_with_mnemonic(_("_帮助"));
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(i4), m_help);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), i4);

    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
}

static void
build_controls(ScApp *a, GtkWidget *box)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *btn;

    btn = gtk_button_new_from_icon_name("media-skip-backward", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text(btn, _("上一曲"));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_prev_clicked), a);
    gtk_box_pack_start(GTK_BOX(row), btn, FALSE, FALSE, 0);

    a->play_btn = gtk_button_new_from_icon_name("media-playback-start", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text(a->play_btn, _("播放/暂停"));
    g_signal_connect(a->play_btn, "clicked", G_CALLBACK(on_play_clicked), a);
    gtk_box_pack_start(GTK_BOX(row), a->play_btn, FALSE, FALSE, 0);

    btn = gtk_button_new_from_icon_name("media-skip-forward", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text(btn, _("下一曲"));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_next_clicked), a);
    gtk_box_pack_start(GTK_BOX(row), btn, FALSE, FALSE, 0);

    btn = gtk_button_new_from_icon_name("media-playback-stop", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text(btn, _("停止"));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_stop_clicked), a);
    gtk_box_pack_start(GTK_BOX(row), btn, FALSE, FALSE, 0);

    a->title_label = gtk_label_new(_("未在播放"));
    gtk_label_set_ellipsize(GTK_LABEL(a->title_label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(a->title_label, TRUE);
    gtk_box_pack_start(GTK_BOX(row), a->title_label, TRUE, TRUE, 6);

    gtk_box_pack_start(GTK_BOX(row), gtk_image_new_from_icon_name("audio-volume-high",
                                                                  GTK_ICON_SIZE_BUTTON),
                       FALSE, FALSE, 0);
    a->vol_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    gtk_scale_set_draw_value(GTK_SCALE(a->vol_scale), FALSE);
    gtk_widget_set_size_request(a->vol_scale, 110, -1);
    gtk_range_set_value(GTK_RANGE(a->vol_scale), (a->config ? a->config->volume : 0.8) * 100.0);
    g_signal_connect(a->vol_scale, "value-changed", G_CALLBACK(on_vol_changed), a);
    gtk_box_pack_start(GTK_BOX(row), a->vol_scale, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 4);

    /* 进度条 + 封面 */
    GtkWidget *row2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    a->cover_image = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    gtk_widget_set_size_request(a->cover_image, 72, 72);
    gtk_box_pack_start(GTK_BOX(row2), a->cover_image, FALSE, FALSE, 0);

    a->pos_label = gtk_label_new("--:--");
    gtk_box_pack_start(GTK_BOX(row2), a->pos_label, FALSE, FALSE, 0);

    a->seek_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1000, 1);
    gtk_scale_set_draw_value(GTK_SCALE(a->seek_scale), FALSE);
    gtk_widget_set_hexpand(a->seek_scale, TRUE);
    g_signal_connect(a->seek_scale, "value-changed", G_CALLBACK(on_seek_changed), a);
    g_signal_connect(a->seek_scale, "button-press-event",
                     G_CALLBACK(on_seek_button_press), a);
    g_signal_connect(a->seek_scale, "button-release-event",
                     G_CALLBACK(on_seek_button_release), a);
    gtk_box_pack_start(GTK_BOX(row2), a->seek_scale, TRUE, TRUE, 0);

    a->dur_label = gtk_label_new("--:--");
    gtk_box_pack_start(GTK_BOX(row2), a->dur_label, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(box), row2, FALSE, FALSE, 4);
}

static void
build_views(ScApp *a, GtkWidget *box)
{
    GtkWidget *nb = gtk_notebook_new();
    GtkWidget *pl_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *lb_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *scroll;

    /* 播放列表 */
    a->playlist_store = gtk_list_store_new(PL_N_COLS,
                                           G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_INT);
    a->playlist_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(a->playlist_store));
    add_text_column(a->playlist_view, _("标题"), PL_COL_TITLE, TRUE);
    add_text_column(a->playlist_view, _("艺术家"), PL_COL_ARTIST, FALSE);
    add_text_column(a->playlist_view, _("专辑"), PL_COL_ALBUM, FALSE);
    add_text_column(a->playlist_view, _("时长"), PL_COL_DUR, FALSE);
    g_signal_connect(a->playlist_view, "row-activated",
                     G_CALLBACK(playlist_row_activated), a);

    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), a->playlist_view);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_pack_start(GTK_BOX(pl_box), scroll, TRUE, TRUE, 0);
    gtk_notebook_append_page(GTK_NOTEBOOK(nb), pl_box, gtk_label_new(_("播放列表")));

    /* 媒体库 */
    a->search_entry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(a->search_entry), _("搜索标题 / 艺术家 / 专辑"));
    g_signal_connect(a->search_entry, "search-changed", G_CALLBACK(on_search_changed), a);
    gtk_box_pack_start(GTK_BOX(lb_box), a->search_entry, FALSE, FALSE, 0);

    a->library_store = gtk_list_store_new(LB_N_COLS,
                                          G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                          G_TYPE_STRING, G_TYPE_STRING);
    a->library_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(a->library_store));
    add_text_column(a->library_view, _("标题"), LB_COL_TITLE, TRUE);
    add_text_column(a->library_view, _("艺术家"), LB_COL_ARTIST, FALSE);
    add_text_column(a->library_view, _("专辑"), LB_COL_ALBUM, FALSE);
    add_text_column(a->library_view, _("时长"), LB_COL_DUR, FALSE);
    g_signal_connect(a->library_view, "row-activated",
                     G_CALLBACK(library_row_activated), a);

    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), a->library_view);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_pack_start(GTK_BOX(lb_box), scroll, TRUE, TRUE, 0);
    gtk_notebook_append_page(GTK_NOTEBOOK(nb), lb_box, gtk_label_new(_("媒体库")));

    gtk_widget_set_vexpand(nb, TRUE);
    gtk_box_pack_start(GTK_BOX(box), nb, TRUE, TRUE, 0);
}

static gboolean
on_window_delete(GtkWidget *w, GdkEvent *ev, gpointer data)
{
    ScApp *a = data;
    if (a->config) {
        GtkAllocation alloc;
        gtk_widget_get_allocation(a->window, &alloc);
        a->config->win_width = alloc.width;
        a->config->win_height = alloc.height;
        sc_config_save(a->config);
    }
    sc_app_quit(a);
    return TRUE;
}

void
sc_ui_build(ScApp *a)
{
    GtkWidget *vbox;

    a->window = gtk_application_window_new(GTK_APPLICATION(a->app));
    gtk_window_set_title(GTK_WINDOW(a->window), "SCMusic");
    gtk_window_set_default_size(GTK_WINDOW(a->window),
                                a->config ? a->config->win_width : 900,
                                a->config ? a->config->win_height : 620);
    gtk_window_set_icon_name(GTK_WINDOW(a->window), "scmusic");

    vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(a->window), vbox);

    build_menubar(a, vbox);
    build_controls(a, vbox);
    build_views(a, vbox);

    a->status_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(a->status_label), 0.0);
    gtk_widget_set_margin_start(a->status_label, 8);
    gtk_widget_set_margin_end(a->status_label, 8);
    gtk_widget_set_margin_bottom(a->status_label, 4);
    gtk_box_pack_start(GTK_BOX(vbox), a->status_label, FALSE, FALSE, 0);

    g_signal_connect(a->window, "delete-event", G_CALLBACK(on_window_delete), a);
}

void
sc_ui_show(ScApp *a)
{
    if (!a->window)
        return;
    gtk_widget_show_all(a->window);
    a->window_visible = TRUE;
}

/* ------------------------------------------------------------ 状态更新 -- */
void
sc_ui_set_status(ScApp *a, const char *msg)
{
    set_label_text(a->status_label, msg);
}

void
sc_ui_update_track(ScApp *a, ScTrack *t)
{
    if (!t) {
        set_label_text(a->title_label, _("未在播放"));
        if (a->cover_image)
            gtk_image_set_from_icon_name(GTK_IMAGE(a->cover_image),
                                         "audio-x-generic", GTK_ICON_SIZE_DIALOG);
        return;
    }

    char *title = sc_track_display_title(t);
    char *artist = sc_track_display_artist(t);
    char *text = g_strdup_printf("%s — %s", artist, title);
    set_label_text(a->title_label, text);
    g_free(title);
    g_free(artist);
    g_free(text);

    if (a->cover_image) {
        if (t->cover && g_file_test(t->cover, G_FILE_TEST_IS_REGULAR)) {
            GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(t->cover, 72, 72, TRUE, NULL);
            if (pb) {
                gtk_image_set_from_pixbuf(GTK_IMAGE(a->cover_image), pb);
                g_object_unref(pb);
            }
        } else {
            gtk_image_set_from_icon_name(GTK_IMAGE(a->cover_image),
                                         "audio-x-generic", GTK_ICON_SIZE_DIALOG);
        }
    }

    if (a->seek_scale) {
        a->suppress_seek = TRUE;
        gtk_range_set_range(GTK_RANGE(a->seek_scale), 0,
                            t->duration_ms > 0 ? t->duration_ms : 1000);
        gtk_range_set_value(GTK_RANGE(a->seek_scale), 0);
        a->suppress_seek = FALSE;
    }
    char *dur = fmt_time(t->duration_ms);
    set_label_text(a->dur_label, dur);
    g_free(dur);
    set_label_text(a->pos_label, "00:00");
}

void
sc_ui_update_state(ScApp *a, gboolean playing)
{
    if (!a->play_btn)
        return;
    gtk_button_set_image(GTK_BUTTON(a->play_btn),
                         gtk_image_new_from_icon_name(playing ? "media-playback-pause"
                                                              : "media-playback-start",
                                                      GTK_ICON_SIZE_BUTTON));
}

/* 只刷新位置读数，不动进度条本身。拖动进度条时调用，
 * 避免 gtk_range_set_value 把滑块拽回播放位置。 */
void
sc_ui_update_position_labels(ScApp *a, gint64 pos_ms)
{
    char *p;

    if (!a)
        return;
    p = fmt_time(pos_ms);
    set_label_text(a->pos_label, p);
    g_free(p);
}

void
sc_ui_update_position(ScApp *a, gint64 pos_ms, gint64 dur_ms)
{
    char *p, *d;

    if (a->seek_scale && dur_ms > 0 && !a->seek_dragging) {
        a->suppress_seek = TRUE;
        gtk_range_set_range(GTK_RANGE(a->seek_scale), 0, dur_ms);
        gtk_range_set_value(GTK_RANGE(a->seek_scale), pos_ms);
        a->suppress_seek = FALSE;
    }
    p = fmt_time(pos_ms);
    d = fmt_time(dur_ms);
    set_label_text(a->pos_label, p);
    set_label_text(a->dur_label, d);
    g_free(p);
    g_free(d);
}
