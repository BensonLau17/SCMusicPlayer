/* SCMusic - 标签与封面读取（TagLib C++ 实现，对外暴露 C 接口）
 *
 * 读内嵌标签：标题 / 艺术家 / 专辑 / 流派 / 曲目号 / 年份 / 时长 / 封面
 * 支持格式：MPEG(MP3) / FLAC / Ogg(Vorbis,Opus,Speex,OggFLAC) / MP4(M4A) / ASF(WMA)
 */
#include <string.h>
#include <string>

#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>
#include <taglib/tstring.h>
#include <taglib/tbytevector.h>
#include <taglib/mpegfile.h>
#include <taglib/id3v2tag.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/xiphcomment.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/mp4item.h>
#include <taglib/mp4coverart.h>
#include <taglib/asffile.h>
#include <taglib/asftag.h>
#include <taglib/asfpicture.h>

#include "scmusic.h"

/* ------------------------------------------------------------ 辅助函数 -- */
static char *
dup_string(const TagLib::String &s)
{
    if (s.isEmpty())
        return NULL;
    const char *c = s.toCString(true);   /* true = 转成 UTF-8 */
    return c ? g_strdup(c) : NULL;
}

static void
set_cover(ScTags *out, const TagLib::ByteVector &data, const TagLib::String &mime)
{
    if (data.isEmpty())
        return;
    g_free(out->cover_data);
    out->cover_size = (size_t) data.size();
    out->cover_data = (unsigned char *) g_malloc(out->cover_size);
    memcpy(out->cover_data, data.data(), out->cover_size);
    g_free(out->cover_mime);
    out->cover_mime = dup_string(mime);
    if (!out->cover_mime)
        out->cover_mime = g_strdup("image/jpeg");
}

static char *
lower_ext(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (!dot || dot == path)
        return g_strdup("");
    return g_ascii_strdown(dot, -1);
}

/* --------------------------------------------------------- 内嵌封面提取 -- */
static void
cover_from_mpeg(const char *path, ScTags *out)
{
    TagLib::MPEG::File f(path, false);
    if (!f.isValid())
        return;
    TagLib::ID3v2::Tag *tag = f.ID3v2Tag();
    if (!tag)
        return;
    TagLib::ID3v2::FrameList frames = tag->frameList("APIC");
    for (auto it = frames.begin(); it != frames.end(); ++it) {
        TagLib::ID3v2::AttachedPictureFrame *pic =
            dynamic_cast<TagLib::ID3v2::AttachedPictureFrame *>(*it);
        if (!pic)
            continue;
        TagLib::ByteVector data = pic->picture();
        if (data.isEmpty())
            continue;
        set_cover(out, data, pic->mimeType());
        break;      /* 取第一张 */
    }
}

static void
cover_from_flac(const char *path, ScTags *out)
{
    TagLib::FLAC::File f(path, false);
    if (!f.isValid())
        return;
    TagLib::List<TagLib::FLAC::Picture *> pics = f.pictureList();
    for (auto it = pics.begin(); it != pics.end(); ++it) {
        TagLib::FLAC::Picture *p = *it;
        if (!p)
            continue;
        TagLib::ByteVector data = p->data();
        if (data.isEmpty())
            continue;
        set_cover(out, data, p->mimeType());
        break;
    }
}

static void
cover_from_xiph(TagLib::Tag *tag, ScTags *out)
{
    TagLib::Ogg::XiphComment *xc = dynamic_cast<TagLib::Ogg::XiphComment *>(tag);
    if (!xc)
        return;
    TagLib::List<TagLib::FLAC::Picture *> pics = xc->pictureList();
    for (auto it = pics.begin(); it != pics.end(); ++it) {
        TagLib::FLAC::Picture *p = *it;
        if (!p)
            continue;
        TagLib::ByteVector data = p->data();
        if (data.isEmpty())
            continue;
        set_cover(out, data, p->mimeType());
        break;
    }
}

static void
cover_from_mp4(const char *path, ScTags *out)
{
    TagLib::MP4::File f(path, false);
    if (!f.isValid())
        return;
    TagLib::MP4::Tag *tag = f.tag();
    if (!tag)
        return;
    const TagLib::MP4::ItemMap &items = tag->itemMap();
    auto it = items.find("covr");
    if (it == items.end())
        return;
    TagLib::MP4::CoverArtList arts = it->second.toCoverArtList();
    if (arts.isEmpty())
        return;
    const TagLib::MP4::CoverArt &art = arts.front();
    TagLib::ByteVector data = art.data();
    if (data.isEmpty())
        return;
    const char *mime = "image/jpeg";
    switch (art.format()) {
    case TagLib::MP4::CoverArt::PNG:  mime = "image/png";  break;
    case TagLib::MP4::CoverArt::BMP:  mime = "image/bmp";  break;
    case TagLib::MP4::CoverArt::GIF:  mime = "image/gif";  break;
    case TagLib::MP4::CoverArt::JPEG:
    default:                           mime = "image/jpeg"; break;
    }
    set_cover(out, data, TagLib::String(mime));
}

static void
cover_from_asf(const char *path, ScTags *out)
{
    TagLib::ASF::File f(path, false);
    if (!f.isValid())
        return;
    TagLib::ASF::Tag *tag = f.tag();
    if (!tag)
        return;
    const TagLib::ASF::AttributeListMap &map = tag->attributeListMap();
    auto it = map.find("WM/Picture");
    if (it == map.end())
        return;
    const TagLib::ASF::AttributeList &attrs = it->second;
    for (auto ait = attrs.begin(); ait != attrs.end(); ++ait) {
        TagLib::ASF::Picture pic = ait->toPicture();
        TagLib::ByteVector data = pic.picture();
        if (data.isEmpty())
            continue;
        set_cover(out, data, pic.mimeType());
        break;
    }
}

static void
extract_cover(const char *path, TagLib::FileRef &ref, ScTags *out)
{
    char *ext = lower_ext(path);

    if (g_strcmp0(ext, ".mp3") == 0 || g_strcmp0(ext, ".mp2") == 0 ||
        g_strcmp0(ext, ".mpga") == 0) {
        cover_from_mpeg(path, out);
    } else if (g_strcmp0(ext, ".flac") == 0) {
        cover_from_flac(path, out);
    } else if (g_strcmp0(ext, ".m4a") == 0 || g_strcmp0(ext, ".m4b") == 0 ||
               g_strcmp0(ext, ".mp4") == 0 || g_strcmp0(ext, ".aac") == 0) {
        cover_from_mp4(path, out);
    } else if (g_strcmp0(ext, ".wma") == 0 || g_strcmp0(ext, ".asf") == 0) {
        cover_from_asf(path, out);
    } else if (g_strcmp0(ext, ".ogg") == 0 || g_strcmp0(ext, ".oga") == 0 ||
               g_strcmp0(ext, ".opus") == 0 || g_strcmp0(ext, ".spx") == 0) {
        if (ref.tag())
            cover_from_xiph(ref.tag(), out);
    }
    g_free(ext);
}

/* ------------------------------------------------------------------ 对外 -- */
extern "C" gboolean
sc_tags_read(const char *path, ScTags *out)
{
    if (!out)
        return FALSE;
    memset(out, 0, sizeof(*out));
    if (!path || !*path)
        return FALSE;

    TagLib::FileRef ref(path, true, TagLib::AudioProperties::Average);
    if (ref.isNull())
        return FALSE;

    TagLib::Tag *tag = ref.tag();
    if (tag) {
        out->title    = dup_string(tag->title());
        out->artist   = dup_string(tag->artist());
        out->album    = dup_string(tag->album());
        out->genre    = dup_string(tag->genre());
        out->track_no = (int) tag->track();
        out->year     = (int) tag->year();
    }
    if (ref.audioProperties())
        out->duration_ms = (gint64) ref.audioProperties()->lengthInMilliseconds();

    extract_cover(path, ref, out);
    return TRUE;
}

extern "C" void
sc_tags_clear(ScTags *t)
{
    if (!t)
        return;
    g_free(t->title);
    g_free(t->artist);
    g_free(t->album);
    g_free(t->genre);
    g_free(t->cover_mime);
    g_free(t->cover_data);
    memset(t, 0, sizeof(*t));
}

extern "C" gboolean
sc_is_audio_file(const char *path)
{
    static const char *exts[] = {
        ".mp3", ".mp2", ".mpga", ".flac", ".ogg", ".oga", ".opus", ".spx",
        ".m4a", ".m4b", ".mp4", ".aac", ".wav", ".wma", ".asf", ".ape",
        ".wv", ".mpc", ".aiff", ".aif", ".it", ".mod", ".s3m", ".xm",
        NULL
    };
    char *ext;
    gboolean ok = FALSE;

    if (!path)
        return FALSE;
    ext = lower_ext(path);
    for (int i = 0; exts[i]; i++) {
        if (g_strcmp0(ext, exts[i]) == 0) {
            ok = TRUE;
            break;
        }
    }
    g_free(ext);
    return ok;
}

extern "C" char *
sc_cover_find_local(const char *track_path)
{
    static const char *names[] = {
        "cover.jpg", "cover.jpeg", "cover.png",
        "folder.jpg", "folder.jpeg", "folder.png",
        "front.jpg", "front.jpeg", "front.png",
        NULL
    };
    char *dir;
    char *found = NULL;
    GDir *gd;

    if (!track_path)
        return NULL;
    dir = g_path_get_dirname(track_path);

    /* 先精确匹配 */
    for (int i = 0; names[i] && !found; i++) {
        char *p = g_build_filename(dir, names[i], NULL);
        if (g_file_test(p, G_FILE_TEST_IS_REGULAR))
            found = p;
        else
            g_free(p);
    }

    /* 再做一次大小写不敏感匹配（Windows 整理过的目录常见 Cover.JPG） */
    if (!found) {
        gd = g_dir_open(dir, 0, NULL);
        if (gd) {
            const char *ent;
            while ((ent = g_dir_read_name(gd)) && !found) {
                char *low = g_ascii_strdown(ent, -1);
                for (int i = 0; names[i]; i++) {
                    if (g_strcmp0(low, names[i]) == 0) {
                        found = g_build_filename(dir, ent, NULL);
                        break;
                    }
                }
                g_free(low);
            }
            g_dir_close(gd);
        }
    }

    g_free(dir);
    return found;
}

extern "C" char *
sc_cover_export(const ScTags *t, const char *track_path)
{
    char *dir, *hash, *name, *path;
    const char *ext = "jpg";
    GError *err = NULL;

    if (!t || !t->cover_data || t->cover_size == 0 || !track_path)
        return NULL;

    if (t->cover_mime) {
        if (g_str_has_suffix(t->cover_mime, "png")) ext = "png";
        else if (g_str_has_suffix(t->cover_mime, "gif")) ext = "gif";
        else if (g_str_has_suffix(t->cover_mime, "bmp")) ext = "bmp";
    }

    dir = sc_cover_cache_dir();
    hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, track_path, -1);
    name = g_strdup_printf("%s.%s", hash, ext);
    path = g_build_filename(dir, name, NULL);

    if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        if (!g_file_set_contents(path, (const char *) t->cover_data,
                                 (gssize) t->cover_size, &err)) {
            sc_log("导出内嵌封面失败 %s: %s", path, err ? err->message : "?");
            g_clear_error(&err);
            g_free(path);
            path = NULL;
        }
    }

    g_free(dir);
    g_free(hash);
    g_free(name);
    return path;
}
