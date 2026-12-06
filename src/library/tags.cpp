// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "tags.h"

#include "libraryconstants.h"
#include "tagfile.h"

#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QSet>
#include <aifffile.h>
#include <apefile.h>
#include <apetag.h>
#include <asffile.h>
#include <asfpicture.h>
#include <asftag.h>
#include <attachedpictureframe.h>
#include <exception>
#include <flacfile.h>
#include <flacpicture.h>
#include <id3v2tag.h>
#include <memory>
#include <mp4file.h>
#include <mp4tag.h>
#include <mpcfile.h>
#include <mpegfile.h>
#include <oggflacfile.h>
#include <opusfile.h>
#include <string>
#include <textidentificationframe.h>
#include <tpropertymap.h>
#include <vorbisfile.h>
#include <wavfile.h>
#include <wavpackfile.h>
#include <xiphcomment.h>

namespace tacetos::library {

namespace {

// Section 4.1: names with any letters open on all three systems.
class NativeName
{
public:
#ifdef Q_OS_WIN
    explicit NativeName(const QString &path) : m_name(path.toStdWString()) {}
    TagLib::FileName get() const { return m_name.c_str(); }

private:
    std::wstring m_name;
#else
    explicit NativeName(const QString &path) : m_name(QFile::encodeName(path)) {}
    TagLib::FileName get() const { return m_name.constData(); }

private:
    QByteArray m_name;
#endif
};

QString toQt(const TagLib::String &text)
{
    return QString::fromStdString(text.to8Bit(true));
}

QStringList toQt(const TagLib::StringList &list)
{
    QStringList out;
    for (const TagLib::String &item : list)
        out.append(toQt(item));
    return out;
}

QByteArray toQt(const TagLib::ByteVector &bytes)
{
    return QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size()));
}

TagLib::String latin1(const char *text)
{
    return TagLib::String(text, TagLib::String::Latin1);
}

// Opens the file with the class of the extension. `noReader` is set for the extensions that
// TagLib cannot read at all.
std::unique_ptr<TagLib::File> openFile(const QString &path, bool *noReader,
                                       const QString &format = {})
{
    *noReader = false;
    const QString name = QFileInfo(path).fileName();
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (format.isEmpty() && dot < 0)
        return nullptr;
    const QString ext = format.isEmpty() ? name.mid(dot + 1).toLower() : format;
    const NativeName native(path);
    const TagLib::FileName fileName = native.get();
    const auto style = TagLib::AudioProperties::Average;

    if (ext == QLatin1String("mp3"))
        return std::make_unique<TagLib::MPEG::File>(fileName, true, style);
    if (ext == QLatin1String("flac"))
        return std::make_unique<TagLib::FLAC::File>(fileName, true, style);
    if (ext == QLatin1String("m4a") || ext == QLatin1String("m4b"))
        return std::make_unique<TagLib::MP4::File>(fileName, true, style);
    if (ext == QLatin1String("ogg") || ext == QLatin1String("oga")) {
        auto vorbis = std::make_unique<TagLib::Ogg::Vorbis::File>(fileName, true, style);
        if (vorbis->isValid())
            return vorbis;
        return std::make_unique<TagLib::Ogg::FLAC::File>(fileName, true, style);
    }
    if (ext == QLatin1String("opus"))
        return std::make_unique<TagLib::Ogg::Opus::File>(fileName, true, style);
    if (ext == QLatin1String("wav"))
        return std::make_unique<TagLib::RIFF::WAV::File>(fileName, true, style);
    if (ext == QLatin1String("aif") || ext == QLatin1String("aiff"))
        return std::make_unique<TagLib::RIFF::AIFF::File>(fileName, true, style);
    if (ext == QLatin1String("wma"))
        return std::make_unique<TagLib::ASF::File>(fileName, true, style);
    if (ext == QLatin1String("ape"))
        return std::make_unique<TagLib::APE::File>(fileName, true, style);
    if (ext == QLatin1String("wv"))
        return std::make_unique<TagLib::WavPack::File>(fileName, true, style);
    if (ext == QLatin1String("mpc"))
        return std::make_unique<TagLib::MPC::File>(fileName, true, style);
    if (ext == QLatin1String("aac"))
        *noReader = true;
    return nullptr;
}

// All the values of a property, in order (empty when the property is missing).
QStringList propertyValues(const TagLib::PropertyMap &map, const char *key)
{
    const auto it = map.find(TagLib::String(key));
    if (it == map.end())
        return {};
    return toQt(it->second);
}

// Section 4.2: the first value of the first of the keys that has a non-empty one.
QString textField(const TagLib::PropertyMap &map, std::initializer_list<const char *> keys)
{
    for (const char *key : keys) {
        const QStringList values = propertyValues(map, key);
        if (values.isEmpty())
            continue;
        const QString text = cleanTagText(values.first());
        if (!text.isEmpty())
            return text;
    }
    return {};
}

int yearOf(const QString &date)
{
    if (date.size() < 4)
        return 0;
    for (int i = 0; i < 4; ++i) {
        const ushort c = date.at(i).unicode();
        if (c < '0' || c > '9')
            return 0;
    }
    return date.left(4).toInt();
}

// ---- Grouping (section 4.3) ----

QStringList id3Strings(TagLib::ID3v2::Tag *tag, const char *frameId)
{
    QStringList out;
    if (!tag)
        return out;
    const TagLib::ID3v2::FrameList &frames = tag->frameList(frameId);
    for (const TagLib::ID3v2::Frame *frame : frames) {
        const auto *text = dynamic_cast<const TagLib::ID3v2::TextIdentificationFrame *>(frame);
        if (text)
            out.append(toQt(text->fieldList()));
    }
    return out;
}

QStringList id3Grouping(TagLib::ID3v2::Tag *tag)
{
    return id3Strings(tag, "TIT1") + id3Strings(tag, "GRP1");
}

QStringList xiphGrouping(TagLib::Ogg::XiphComment *comment)
{
    QStringList out;
    if (!comment)
        return out;
    const TagLib::Ogg::FieldListMap &fields = comment->fieldListMap();
    for (const char *key : {"GROUPING", "CONTENTGROUP", "CONTENT GROUP"}) {
        const auto it = fields.find(TagLib::String(key));
        if (it != fields.end())
            out.append(toQt(it->second));
    }
    return out;
}

QStringList mp4Grouping(TagLib::MP4::File *file)
{
    TagLib::MP4::Tag *tag = file->tag();
    if (!tag)
        return {};
    const auto &items = tag->itemMap();
    const auto it = items.find(latin1("\xA9grp"));
    if (it == items.end())
        return {};
    return toQt(it->second.toStringList());
}

QStringList asfGrouping(TagLib::ASF::File *file)
{
    TagLib::ASF::Tag *tag = file->tag();
    if (!tag)
        return {};
    const auto &attributes = tag->attributeListMap();
    const auto it = attributes.find(TagLib::String("WM/ContentGroupDescription"));
    if (it == attributes.end())
        return {};
    QStringList out;
    for (const TagLib::ASF::Attribute &attribute : it->second) {
        if (attribute.type() == TagLib::ASF::Attribute::UnicodeType)
            out.append(toQt(attribute.toString()));
    }
    return out;
}

QStringList nativeGrouping(TagLib::File *file, const TagLib::PropertyMap &properties)
{
    if (auto *f = dynamic_cast<TagLib::MPEG::File *>(file))
        return id3Grouping(f->ID3v2Tag(false));
    if (auto *f = dynamic_cast<TagLib::RIFF::WAV::File *>(file))
        return id3Grouping(f->ID3v2Tag());
    if (auto *f = dynamic_cast<TagLib::RIFF::AIFF::File *>(file))
        return id3Grouping(f->tag());
    if (auto *f = dynamic_cast<TagLib::MP4::File *>(file))
        return mp4Grouping(f);
    if (auto *f = dynamic_cast<TagLib::FLAC::File *>(file))
        return xiphGrouping(f->xiphComment(false));
    if (auto *f = dynamic_cast<TagLib::Ogg::Vorbis::File *>(file))
        return xiphGrouping(f->tag());
    if (auto *f = dynamic_cast<TagLib::Ogg::Opus::File *>(file))
        return xiphGrouping(f->tag());
    if (auto *f = dynamic_cast<TagLib::Ogg::FLAC::File *>(file))
        return xiphGrouping(f->tag());
    if (auto *f = dynamic_cast<TagLib::ASF::File *>(file))
        return asfGrouping(f);
    return propertyValues(properties, "GROUPING");
}

// ---- Embedded art (section 4.4) ----

struct Picture
{
    QByteArray bytes;
    bool front = false;
};

using PictureList = QList<Picture>;

void id3Pictures(TagLib::ID3v2::Tag *tag, PictureList &out)
{
    if (!tag)
        return;
    const TagLib::ID3v2::FrameList &frames = tag->frameList("APIC");
    for (const TagLib::ID3v2::Frame *frame : frames) {
        const auto *picture = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame *>(frame);
        if (picture) {
            out.append({toQt(picture->picture()),
                        picture->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover});
        }
    }
}

void xiphPictures(TagLib::Ogg::XiphComment *comment, PictureList &out)
{
    if (!comment)
        return;
    const auto pictures = comment->pictureList();
    for (const TagLib::FLAC::Picture *picture : pictures)
        out.append({toQt(picture->data()), picture->type() == TagLib::FLAC::Picture::FrontCover});
}

void apePictures(TagLib::APE::Tag *tag, PictureList &out)
{
    if (!tag)
        return;
    const auto &items = tag->itemListMap();
    const auto it = items.find(TagLib::String("COVER ART (FRONT)"));
    if (it == items.end() || it->second.type() != TagLib::APE::Item::Binary)
        return;
    // The item is a file name, a zero byte, then the picture.
    const QByteArray data = toQt(it->second.binaryData());
    const qsizetype zero = data.indexOf('\0');
    if (zero >= 0)
        out.append({data.mid(zero + 1), true});
}

PictureList picturesOf(TagLib::File *file)
{
    PictureList out;
    if (auto *f = dynamic_cast<TagLib::MPEG::File *>(file)) {
        id3Pictures(f->ID3v2Tag(false), out);
    } else if (auto *f = dynamic_cast<TagLib::RIFF::WAV::File *>(file)) {
        id3Pictures(f->ID3v2Tag(), out);
    } else if (auto *f = dynamic_cast<TagLib::RIFF::AIFF::File *>(file)) {
        id3Pictures(f->tag(), out);
    } else if (auto *f = dynamic_cast<TagLib::FLAC::File *>(file)) {
        const auto blocks = f->pictureList();
        for (const TagLib::FLAC::Picture *picture : blocks) {
            out.append(
                {toQt(picture->data()), picture->type() == TagLib::FLAC::Picture::FrontCover});
        }
        xiphPictures(f->xiphComment(false), out);
    } else if (auto *f = dynamic_cast<TagLib::Ogg::Vorbis::File *>(file)) {
        xiphPictures(f->tag(), out);
    } else if (auto *f = dynamic_cast<TagLib::Ogg::Opus::File *>(file)) {
        xiphPictures(f->tag(), out);
    } else if (auto *f = dynamic_cast<TagLib::Ogg::FLAC::File *>(file)) {
        xiphPictures(f->tag(), out);
    } else if (auto *f = dynamic_cast<TagLib::MP4::File *>(file)) {
        TagLib::MP4::Tag *tag = f->tag();
        if (tag) {
            const auto &items = tag->itemMap();
            const auto it = items.find(latin1("covr"));
            if (it != items.end()) {
                const auto covers = it->second.toCoverArtList();
                if (!covers.isEmpty())
                    out.append({toQt(covers.front().data()), false});
            }
        }
    } else if (auto *f = dynamic_cast<TagLib::ASF::File *>(file)) {
        TagLib::ASF::Tag *tag = f->tag();
        if (tag) {
            const auto &attributes = tag->attributeListMap();
            const auto it = attributes.find(TagLib::String("WM/Picture"));
            if (it != attributes.end()) {
                for (const TagLib::ASF::Attribute &attribute : it->second) {
                    if (attribute.type() != TagLib::ASF::Attribute::BytesType)
                        continue;
                    const TagLib::ASF::Picture picture = attribute.toPicture();
                    out.append({toQt(picture.picture()),
                                picture.type() == TagLib::ASF::Picture::FrontCover});
                }
            }
        }
    } else if (auto *f = dynamic_cast<TagLib::APE::File *>(file)) {
        apePictures(f->APETag(false), out);
    } else if (auto *f = dynamic_cast<TagLib::WavPack::File *>(file)) {
        apePictures(f->APETag(false), out);
    } else if (auto *f = dynamic_cast<TagLib::MPC::File *>(file)) {
        apePictures(f->APETag(false), out);
    }
    return out;
}

// The front cover when there is one, else the first picture. The list is not empty.
const Picture *frontPicture(const PictureList &pictures)
{
    for (const Picture &picture : pictures) {
        if (picture.front)
            return &picture;
    }
    return &pictures.first();
}

// The picture of frontPicture(); None when it is not usable.
EmbeddedArt chooseArt(const PictureList &pictures)
{
    if (pictures.isEmpty())
        return {};
    const Picture *chosen = frontPicture(pictures);
    if (chosen->bytes.isEmpty() || chosen->bytes.size() > kArtMaxBytes)
        return {};
    const ArtKind kind = artKindOf(chosen->bytes);
    if (kind == ArtKind::None)
        return {};
    return {kind, chosen->bytes};
}

} // namespace

std::unique_ptr<TagLib::File> openTagFile(const QString &absolutePath)
{
    bool noReader = false;
    return openFile(absolutePath, &noReader);
}

QByteArray readEmbeddedPicture(const QString &absolutePath)
{
    try {
        const std::unique_ptr<TagLib::File> file = openTagFile(absolutePath);
        if (!file || !file->isValid())
            return {};
        const PictureList pictures = picturesOf(file.get());
        if (pictures.isEmpty())
            return {};
        const Picture *chosen = frontPicture(pictures);
        return chosen->bytes.size() > kArtMaxBytes ? QByteArray() : chosen->bytes;
    } catch (const std::exception &) {
        return {};
    }
}

QString statusName(ReadStatus status)
{
    switch (status) {
    case ReadStatus::Ok:
        return QStringLiteral("ok");
    case ReadStatus::NoReader:
        return QStringLiteral("no-reader");
    case ReadStatus::Unreadable:
        break;
    }
    return QStringLiteral("unreadable");
}

QString artName(ArtKind art)
{
    switch (art) {
    case ArtKind::Jpeg:
        return QStringLiteral("jpeg");
    case ArtKind::Png:
        return QStringLiteral("png");
    case ArtKind::None:
        break;
    }
    return QStringLiteral("none");
}

QString cleanTagText(const QString &text)
{
    qsizetype end = 0;
    while (end < text.size() && text.at(end) != QLatin1Char('\n') &&
           text.at(end) != QLatin1Char('\r'))
        ++end;
    QString line = text.left(end);
    if (line.size() > kTagValueMax) {
        line.truncate(kTagValueMax);
        // Never leave half of a surrogate pair.
        if (line.back().isHighSurrogate())
            line.chop(1);
    }
    return line;
}

QStringList groupingFromValues(const QStringList &values)
{
    QStringList out;
    QSet<QString> seen;
    for (const QString &value : values) {
        const QStringList pieces = cleanTagText(value).split(QLatin1Char(';'));
        for (const QString &piece : pieces) {
            const QString name = piece.trimmed();
            const QString folded = name.toCaseFolded();
            if (name.isEmpty() || seen.contains(folded))
                continue;
            seen.insert(folded);
            out.append(name);
        }
    }
    return out;
}

ArtKind artKindOf(const QByteArray &bytes)
{
    static const char jpeg[] = "\xFF\xD8\xFF";
    static const char png[] = "\x89PNG\r\n\x1A\n";
    if (bytes.startsWith(QByteArrayView(jpeg, 3)))
        return ArtKind::Jpeg;
    if (bytes.startsWith(QByteArrayView(png, 8)))
        return ArtKind::Png;
    return ArtKind::None;
}

TrackInfo readTrack(const QString &absolutePath)
{
    return readTrackAs(absolutePath, {});
}

TrackInfo readTrackAs(const QString &absolutePath, const QString &format)
{
    TrackInfo info;
    const QFileInfo fileInfo(absolutePath);
    if (fileInfo.exists()) {
        info.size = fileInfo.size();
        info.modified = fileInfo.lastModified().toMSecsSinceEpoch();
    }

    try {
        bool noReader = false;
        const std::unique_ptr<TagLib::File> file = openFile(absolutePath, &noReader, format);
        if (noReader) {
            info.status = ReadStatus::NoReader;
            return info;
        }
        if (!file || !file->isValid())
            return info;

        const TagLib::PropertyMap properties = file->properties();
        info.title = textField(properties, {"TITLE"});
        info.artist = textField(properties, {"ARTIST"});
        info.albumArtist = textField(properties, {"ALBUMARTIST", "ALBUM ARTIST"});
        info.album = textField(properties, {"ALBUM"});
        info.track = textField(properties, {"TRACKNUMBER"});
        info.disc = textField(properties, {"DISCNUMBER"});
        info.year = yearOf(textField(properties, {"DATE"}));
        info.genre = textField(properties, {"GENRE"});
        info.composer = textField(properties, {"COMPOSER"});
        info.grouping = groupingFromValues(nativeGrouping(file.get(), properties));

        if (const TagLib::AudioProperties *audio = file->audioProperties()) {
            info.durationMs = audio->lengthInMilliseconds();
            info.bitrateKbps = audio->bitrate();
            info.sampleRate = audio->sampleRate();
            info.channels = audio->channels();
        }
        info.art = chooseArt(picturesOf(file.get())).kind;
        info.status = ReadStatus::Ok;
    } catch (const std::exception &) {
        TrackInfo failed;
        failed.size = info.size;
        failed.modified = info.modified;
        return failed;
    }
    return info;
}

EmbeddedArt readEmbeddedArt(const QString &absolutePath)
{
    try {
        bool noReader = false;
        const std::unique_ptr<TagLib::File> file = openFile(absolutePath, &noReader);
        if (!file || !file->isValid())
            return {};
        return chooseArt(picturesOf(file.get()));
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace tacetos::library
