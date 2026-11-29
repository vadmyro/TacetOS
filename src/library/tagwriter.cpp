// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "tagwriter.h"

#include "libraryconstants.h"
#include "tags.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <exception>
#include <filesystem>
#include <flacfile.h>
#include <id3v2tag.h>
#include <memory>
#include <mp4file.h>
#include <mp4item.h>
#include <mp4tag.h>
#include <mpegfile.h>
#include <oggflacfile.h>
#include <opusfile.h>
#include <string>
#include <system_error>
#include <textidentificationframe.h>
#include <vorbisfile.h>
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

std::filesystem::path fsPath(const QString &path)
{
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(QFile::encodeName(path).constData());
#endif
}

TagLib::String tl(const QString &text)
{
    return TagLib::String(text.toStdString(), TagLib::String::UTF8);
}

TagLib::String latin1(const char *text)
{
    return TagLib::String(text, TagLib::String::Latin1);
}

QString extensionOf(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? QString() : name.mid(dot + 1).toLower();
}

bool isMp4(const QString &format)
{
    return format == QLatin1String("m4a") || format == QLatin1String("m4b");
}

bool isXiph(const QString &format)
{
    return format == QLatin1String("flac") || format == QLatin1String("ogg") ||
           format == QLatin1String("oga") || format == QLatin1String("opus");
}

bool hasControlCharacter(const QString &text)
{
    for (const QChar c : text) {
        if (c.unicode() < 32 || c.unicode() == 127)
            return true;
    }
    return false;
}

// Section 5.1: one line, no control character, at most kTagValueMax characters.
bool validText(const QString &text)
{
    return text.size() <= kTagValueMax && !hasControlCharacter(text);
}

// Section 5.1: `N` or `N/M` with ASCII digits, each between 0 and 65535. The numbers go in
// `first` and `second` (0 when there is no second one).
bool parseNumberPair(const QString &text, int *first, int *second)
{
    const QStringList parts = text.split(QLatin1Char('/'));
    if (parts.size() > 2)
        return false;
    int numbers[2] = {0, 0};
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const QString &part = parts.at(i);
        if (part.isEmpty() || part.size() > 5)
            return false;
        for (const QChar c : part) {
            if (c.unicode() < '0' || c.unicode() > '9')
                return false;
        }
        const int number = part.toInt();
        if (number > 65535)
            return false;
        numbers[i] = number;
    }
    *first = numbers[0];
    *second = numbers[1];
    return true;
}

// Section 9: 1 to kNameMax characters, no `;`, no control character, no white space at
// the start or the end.
bool validCategory(const QString &name)
{
    return !name.isEmpty() && name.size() <= kNameMax && !name.contains(QLatin1Char(';')) &&
           !hasControlCharacter(name) && name == name.trimmed();
}

// Section 5.1: the categories as written: case-folded doubles dropped, first spelling kept.
QStringList distinctCategories(const QStringList &categories)
{
    QStringList out;
    QSet<QString> seen;
    for (const QString &name : categories) {
        const QString folded = name.toCaseFolded();
        if (seen.contains(folded))
            continue;
        seen.insert(folded);
        out.append(name);
    }
    return out;
}

QString groupingValue(const QStringList &categories)
{
    return distinctCategories(categories).join(kGroupingSeparator);
}

// ---- Writing to the copy (section 5.2) ----

void setId3Text(TagLib::ID3v2::Tag *tag, const char *id, const QString &value)
{
    tag->removeFrames(TagLib::ByteVector(id));
    if (value.isEmpty())
        return;
    auto *frame =
        new TagLib::ID3v2::TextIdentificationFrame(TagLib::ByteVector(id), TagLib::String::UTF8);
    frame->setText(tl(value));
    tag->addFrame(frame);
}

bool writeMp3(const QString &path, const TagChanges &changes, QString *error)
{
    const NativeName name(path);
    TagLib::MPEG::File file(name.get(), false, TagLib::AudioProperties::Average);
    if (!file.isValid() || file.readOnly()) {
        *error = QStringLiteral("the file cannot be opened for writing");
        return false;
    }
    // Section 5.2: 2.4 stays 2.4, 2.2 and 2.3 are written as 2.3, a new tag is 2.3.
    const bool had = file.hasID3v2Tag();
    TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
    const bool keepV4 = had && tag->header() && tag->header()->majorVersion() == 4;

    if (changes.title)
        setId3Text(tag, "TIT2", *changes.title);
    if (changes.artist)
        setId3Text(tag, "TPE1", *changes.artist);
    if (changes.albumArtist)
        setId3Text(tag, "TPE2", *changes.albumArtist);
    if (changes.album)
        setId3Text(tag, "TALB", *changes.album);
    if (changes.track)
        setId3Text(tag, "TRCK", *changes.track);
    if (changes.disc)
        setId3Text(tag, "TPOS", *changes.disc);
    if (changes.grouping) {
        const QString value = groupingValue(*changes.grouping);
        const bool hasGrp1 = !tag->frameList("GRP1").isEmpty();
        setId3Text(tag, "TIT1", value);
        if (hasGrp1 || value.isEmpty())
            setId3Text(tag, "GRP1", value);
    }
    const bool saved =
        file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone,
                  keepV4 ? TagLib::ID3v2::v4 : TagLib::ID3v2::v3, TagLib::File::DoNotDuplicate);
    if (!saved)
        *error = QStringLiteral("TagLib could not save the file");
    return saved;
}

void setMp4Text(TagLib::MP4::Tag *tag, const char *key, const QString &value)
{
    if (value.isEmpty())
        tag->removeItem(latin1(key));
    else
        tag->setItem(latin1(key), TagLib::MP4::Item(TagLib::StringList(tl(value))));
}

void setMp4Pair(TagLib::MP4::Tag *tag, const char *key, const QString &value)
{
    int first = 0;
    int second = 0;
    if (value.isEmpty() || !parseNumberPair(value, &first, &second))
        tag->removeItem(latin1(key));
    else
        tag->setItem(latin1(key), TagLib::MP4::Item(first, second));
}

bool writeMp4(const QString &path, const TagChanges &changes, QString *error)
{
    const NativeName name(path);
    TagLib::MP4::File file(name.get(), false, TagLib::AudioProperties::Average);
    TagLib::MP4::Tag *tag = file.isValid() ? file.tag() : nullptr;
    if (!tag || file.readOnly()) {
        *error = QStringLiteral("the file cannot be opened for writing");
        return false;
    }
    if (changes.title)
        setMp4Text(tag, "\xA9nam", *changes.title);
    if (changes.artist)
        setMp4Text(tag,
                   "\xA9"
                   "ART",
                   *changes.artist);
    if (changes.albumArtist)
        setMp4Text(tag, "aART", *changes.albumArtist);
    if (changes.album)
        setMp4Text(tag,
                   "\xA9"
                   "alb",
                   *changes.album);
    if (changes.track)
        setMp4Pair(tag, "trkn", *changes.track);
    if (changes.disc)
        setMp4Pair(tag, "disk", *changes.disc);
    if (changes.grouping)
        setMp4Text(tag, "\xA9grp", groupingValue(*changes.grouping));
    if (!file.save()) {
        *error = QStringLiteral("TagLib could not save the file");
        return false;
    }
    return true;
}

// A Xiph field is written by removing every field of that name, then adding one.
void setXiphField(TagLib::Ogg::XiphComment *comment, const char *key, const QString &value)
{
    comment->removeFields(TagLib::String(key));
    if (!value.isEmpty())
        comment->addField(TagLib::String(key), tl(value), true);
}

void applyXiph(TagLib::Ogg::XiphComment *comment, const TagChanges &changes)
{
    if (changes.title)
        setXiphField(comment, "TITLE", *changes.title);
    if (changes.artist)
        setXiphField(comment, "ARTIST", *changes.artist);
    if (changes.albumArtist) {
        setXiphField(comment, "ALBUMARTIST", *changes.albumArtist);
        comment->removeFields(TagLib::String("ALBUM ARTIST"));
    }
    if (changes.album)
        setXiphField(comment, "ALBUM", *changes.album);
    if (changes.track)
        setXiphField(comment, "TRACKNUMBER", *changes.track);
    if (changes.disc)
        setXiphField(comment, "DISCNUMBER", *changes.disc);
    if (changes.grouping) {
        setXiphField(comment, "GROUPING", groupingValue(*changes.grouping));
        comment->removeFields(TagLib::String("CONTENTGROUP"));
        comment->removeFields(TagLib::String("CONTENT GROUP"));
    }
}

bool writeXiph(const QString &path, const QString &format, const TagChanges &changes,
               QString *error)
{
    const NativeName name(path);
    const auto style = TagLib::AudioProperties::Average;
    const QString failure = QStringLiteral("the file cannot be opened for writing");

    if (format == QLatin1String("flac")) {
        TagLib::FLAC::File file(name.get(), false, style);
        if (!file.isValid() || file.readOnly()) {
            *error = failure;
            return false;
        }
        applyXiph(file.xiphComment(true), changes);
        if (!file.save()) {
            *error = QStringLiteral("TagLib could not save the file");
            return false;
        }
        return true;
    }
    if (format == QLatin1String("opus")) {
        TagLib::Ogg::Opus::File file(name.get(), false, style);
        if (!file.isValid() || file.readOnly() || !file.tag()) {
            *error = failure;
            return false;
        }
        applyXiph(file.tag(), changes);
        if (!file.save()) {
            *error = QStringLiteral("TagLib could not save the file");
            return false;
        }
        return true;
    }
    // `ogg` and `oga`: Vorbis, then Ogg FLAC when the stream is not Vorbis (section 4.1).
    TagLib::Ogg::Vorbis::File vorbis(name.get(), false, style);
    if (vorbis.isValid()) {
        if (vorbis.readOnly() || !vorbis.tag()) {
            *error = failure;
            return false;
        }
        applyXiph(vorbis.tag(), changes);
        if (!vorbis.save()) {
            *error = QStringLiteral("TagLib could not save the file");
            return false;
        }
        return true;
    }
    TagLib::Ogg::FLAC::File flac(name.get(), false, style);
    if (!flac.isValid() || flac.readOnly() || !flac.tag()) {
        *error = failure;
        return false;
    }
    applyXiph(flac.tag(), changes);
    if (!flac.save()) {
        *error = QStringLiteral("TagLib could not save the file");
        return false;
    }
    return true;
}

// Section 5.3 step 3: opens the copy with the class of the format and applies the changes.
bool applyChanges(const QString &path, const QString &format, const TagChanges &changes,
                  QString *error)
{
    try {
        if (format == QLatin1String("mp3"))
            return writeMp3(path, changes, error);
        if (isMp4(format))
            return writeMp4(path, changes, error);
        return writeXiph(path, format, changes, error);
    } catch (const std::exception &e) {
        *error = QString::fromUtf8(e.what());
    } catch (...) {
        *error = QStringLiteral("unknown error from TagLib");
    }
    return false;
}

// ---- Reading the copy again (section 5.3 step 4) ----

// The numbers of an `N/M` text as TagLib reads them back from an MP4 file: it reads two
// signed 16-bit numbers, so 40000 comes back as -25536. Taken modulo 65536 they are the same.
bool readPair(const QString &text, int *first, int *second)
{
    const QStringList parts = text.split(QLatin1Char('/'));
    if (parts.size() > 2)
        return false;
    int numbers[2] = {0, 0};
    for (qsizetype i = 0; i < parts.size(); ++i) {
        bool ok = false;
        const int number = parts.at(i).toInt(&ok);
        if (!ok)
            return false;
        numbers[i] = (number % 65536 + 65536) % 65536;
    }
    *first = numbers[0];
    *second = numbers[1];
    return true;
}

bool sameNumberPair(const QString &written, const QString &read)
{
    int a1 = 0;
    int a2 = 0;
    int b1 = 0;
    int b2 = 0;
    if (written.isEmpty() || read.isEmpty()) {
        // The format stores two numbers: `0` is the same as no number.
        const QString &other = written.isEmpty() ? read : written;
        return other.isEmpty() || (readPair(other, &a1, &a2) && a1 == 0 && a2 == 0);
    }
    return readPair(written, &a1, &a2) && readPair(read, &b1, &b2) && a1 == b1 && a2 == b2;
}

bool readsBackAsWritten(const TrackInfo &info, const QString &format, const TagChanges &changes)
{
    if (info.status != ReadStatus::Ok)
        return false;
    if (changes.title && info.title != *changes.title)
        return false;
    if (changes.artist && info.artist != *changes.artist)
        return false;
    if (changes.albumArtist && info.albumArtist != *changes.albumArtist)
        return false;
    if (changes.album && info.album != *changes.album)
        return false;
    if (isMp4(format)) {
        if (changes.track && !sameNumberPair(*changes.track, info.track))
            return false;
        if (changes.disc && !sameNumberPair(*changes.disc, info.disc))
            return false;
    } else {
        if (changes.track && info.track != *changes.track)
            return false;
        if (changes.disc && info.disc != *changes.disc)
            return false;
    }
    if (changes.grouping && info.grouping != groupingFromValues({groupingValue(*changes.grouping)}))
        return false;
    return true;
}

WriteResult refuse(WriteOutcome outcome, const QString &format, const QString &error = {},
                   const QString &field = {})
{
    WriteResult result;
    result.outcome = outcome;
    result.format = format;
    result.error = error;
    result.field = field;
    return result;
}

} // namespace

bool TagChanges::isEmpty() const
{
    return fieldNames().isEmpty();
}

QStringList TagChanges::fieldNames() const
{
    QStringList names;
    if (title)
        names.append(QStringLiteral("title"));
    if (artist)
        names.append(QStringLiteral("artist"));
    if (albumArtist)
        names.append(QStringLiteral("albumArtist"));
    if (album)
        names.append(QStringLiteral("album"));
    if (track)
        names.append(QStringLiteral("track"));
    if (disc)
        names.append(QStringLiteral("disc"));
    if (grouping)
        names.append(QStringLiteral("grouping"));
    return names;
}

QString outcomeName(WriteOutcome outcome)
{
    switch (outcome) {
    case WriteOutcome::Ok:
        return QStringLiteral("ok");
    case WriteOutcome::FormatNotWritten:
        return QStringLiteral("format-not-written");
    case WriteOutcome::InvalidValue:
        return QStringLiteral("invalid-value");
    case WriteOutcome::OutsideLibrary:
        return QStringLiteral("outside-library");
    case WriteOutcome::CopyFailed:
        return QStringLiteral("copy-failed");
    case WriteOutcome::SaveFailed:
        return QStringLiteral("save-failed");
    case WriteOutcome::CheckFailed:
        return QStringLiteral("check-failed");
    case WriteOutcome::ReplaceFailed:
        break;
    }
    return QStringLiteral("replace-failed");
}

bool isWritableFormat(const QString &format)
{
    return format == QLatin1String("mp3") || isXiph(format) || isMp4(format);
}

QString firstInvalidField(const TagChanges &changes, const QString &format)
{
    const auto text = [](const std::optional<QString> &value) {
        return value && !validText(*value);
    };
    if (text(changes.title))
        return QStringLiteral("title");
    if (text(changes.artist))
        return QStringLiteral("artist");
    if (text(changes.albumArtist))
        return QStringLiteral("albumArtist");
    if (text(changes.album))
        return QStringLiteral("album");
    const auto number = [&](const std::optional<QString> &value) {
        if (!value)
            return false;
        if (!validText(*value))
            return true;
        int first = 0;
        int second = 0;
        return isMp4(format) && !value->isEmpty() && !parseNumberPair(*value, &first, &second);
    };
    if (number(changes.track))
        return QStringLiteral("track");
    if (number(changes.disc))
        return QStringLiteral("disc");
    if (changes.grouping) {
        for (const QString &name : *changes.grouping) {
            if (!validCategory(name))
                return QStringLiteral("grouping");
        }
        if (!validText(groupingValue(*changes.grouping)))
            return QStringLiteral("grouping");
    }
    return {};
}

std::optional<WalkedFile> locateTrack(const QString &root, const QString &absolutePath)
{
    const QString rootPath = QDir::cleanPath(QFileInfo(root).absoluteFilePath());
    const QString filePath = QDir::cleanPath(QFileInfo(absolutePath).absoluteFilePath());
    const QString relative = QDir(rootPath).relativeFilePath(filePath);
    if (QDir::isAbsolutePath(relative) || relative == QLatin1String("..") ||
        relative.startsWith(QLatin1String("../")))
        return std::nullopt;
    const QStringList parts = relative.split(QLatin1Char('/'));
    if (parts.size() < 2)
        return std::nullopt;
    for (Area area : {Area::Inbox, Area::Music, Area::Podcasts, Area::Audiobooks}) {
        if (parts.first() != areaFolder(area))
            continue;
        WalkedFile file;
        file.path = relative;
        file.area = area;
        file.format = trackFormat(parts.last());
        if (file.format.isEmpty())
            return std::nullopt;
        return file;
    }
    return std::nullopt;
}

WriteResult writeTags(const QString &root, const QString &absolutePath, const TagChanges &changes,
                      const WriteHooks &hooks)
{
    const QString format = extensionOf(absolutePath);
    if (!isWritableFormat(format))
        return refuse(WriteOutcome::FormatNotWritten, format);
    const QString invalid = firstInvalidField(changes, format);
    if (!invalid.isEmpty())
        return refuse(WriteOutcome::InvalidValue, format, {}, invalid);
    if (!locateTrack(root, absolutePath))
        return refuse(WriteOutcome::OutsideLibrary, format);

    const QFileInfo original(absolutePath);
    const QString temporary = original.absolutePath() + QLatin1Char('/') + kTemporaryWritePrefix +
                              original.fileName() + kTemporaryWriteSuffix;
    const auto step = [&](WriteStep which) { return !hooks.step || hooks.step(which, temporary); };
    const auto fail = [&](WriteOutcome outcome, const QString &error) {
        QFile::remove(temporary);
        return refuse(outcome, format, error);
    };

    // Step 2: the copy, next to the original.
    QFile::remove(temporary);
    QFile source(absolutePath);
    if (!step(WriteStep::Copy) || !source.copy(temporary))
        return fail(WriteOutcome::CopyFailed, source.errorString());

    // Step 3: the copy is opened and saved. It must be writable for that, whatever the
    // permissions of the original; they are given back before it replaces the original.
    const QFileDevice::Permissions permissions = QFile::permissions(absolutePath);
    QFile::setPermissions(temporary, permissions | QFileDevice::WriteOwner);
    QString error;
    if (!step(WriteStep::Save))
        return fail(WriteOutcome::SaveFailed, QStringLiteral("the save was stopped"));
    if (!applyChanges(temporary, format, changes, &error))
        return fail(WriteOutcome::SaveFailed, error);
    QFile::setPermissions(temporary, permissions);

    // Step 4: the copy is read again, every field written must read back as written.
    if (!step(WriteStep::Check))
        return fail(WriteOutcome::CheckFailed, QStringLiteral("the check was stopped"));
    if (!readsBackAsWritten(readTrackAs(temporary, format), format, changes))
        return fail(WriteOutcome::CheckFailed, QStringLiteral("a field does not read back"));

    // Step 5: one rename that replaces the original.
    std::error_code code;
    if (!step(WriteStep::Replace))
        return fail(WriteOutcome::ReplaceFailed, QStringLiteral("the replace was stopped"));
    std::filesystem::rename(fsPath(temporary), fsPath(absolutePath), code);
    if (code)
        return fail(WriteOutcome::ReplaceFailed, QString::fromStdString(code.message()));

    WriteResult result;
    result.format = format;
    return result;
}

} // namespace tacetos::library
