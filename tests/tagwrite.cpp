/* 测试辅助：给 MP3 写入标签并嵌入封面（用于验证 SCMusic 的内嵌标签/封面读取） */
#include <cstdio>
#include <cstdlib>

#include <taglib/mpegfile.h>
#include <taglib/id3v2tag.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/tbytevector.h>
#include <taglib/tstring.h>

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s file.mp3 cover.png\n", argv[0]);
        return 1;
    }

    TagLib::MPEG::File f(argv[1], false);
    if (!f.isValid()) {
        fprintf(stderr, "invalid file: %s\n", argv[1]);
        return 1;
    }

    TagLib::ID3v2::Tag *tag = f.ID3v2Tag(true);
    tag->setTitle(TagLib::String("测试标题 Test Title", TagLib::String::UTF8));
    tag->setArtist(TagLib::String("ScienceLinux", TagLib::String::UTF8));
    tag->setAlbum(TagLib::String("SC 演示专辑", TagLib::String::UTF8));
    tag->setGenre(TagLib::String("Test", TagLib::String::UTF8));
    tag->setTrack(3);
    tag->setYear(2026);

    FILE *fp = fopen(argv[2], "rb");
    if (!fp) {
        fprintf(stderr, "cannot open cover: %s\n", argv[2]);
        return 1;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *buf = (char *) malloc((size_t) sz);
    if (!buf) {
        fclose(fp);
        return 1;
    }
    if (fread(buf, 1, (size_t) sz, fp) != (size_t) sz) {
        fclose(fp);
        free(buf);
        fprintf(stderr, "short read\n");
        return 1;
    }
    fclose(fp);

    TagLib::ID3v2::AttachedPictureFrame *pic = new TagLib::ID3v2::AttachedPictureFrame();
    pic->setMimeType("image/png");
    pic->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
    pic->setPicture(TagLib::ByteVector(buf, (unsigned int) sz));
    tag->addFrame(pic);
    free(buf);

    if (!f.save()) {
        fprintf(stderr, "save failed\n");
        return 1;
    }
    printf("tagwrite ok: %s\n", argv[1]);
    return 0;
}
