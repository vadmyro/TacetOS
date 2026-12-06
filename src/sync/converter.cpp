// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "converter.h"

#include "tagfile.h"
#include "tags.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMutex>
#include <QProcess>
#include <QStandardPaths>
#include <asfproperties.h>
#include <attachedpictureframe.h>
#include <flacfile.h>
#include <id3v2tag.h>
#include <mp4properties.h>
#include <mpegfile.h>
#include <oggflacfile.h>
#include <textidentificationframe.h>
#include <tpropertymap.h>
#include <vorbisfile.h>
#include <wavpackproperties.h>

namespace tacetos::sync {

namespace {

// How long ffmpeg may take to say its version or its encoders.
constexpr int kAskTimeoutMs = 15000;
constexpr int kPollMs = 20;

bool ask(const QString &program, const QString &question, QString *answer)
{
    QProcess process;
    process.start(program, {QStringLiteral("-hide_banner"), question});
    if (!process.waitForFinished(kAskTimeoutMs))
        return false;
    *answer = QString::fromUtf8(process.readAllStandardOutput());
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

// The file name as TagLib wants it: UTF-16 on Windows, the bytes of the system elsewhere.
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

Codec codecOfFile(TagLib::File *file, bool *lossless)
{
    if (dynamic_cast<TagLib::Ogg::Vorbis::File *>(file))
        return Codec::Vorbis;
    if (dynamic_cast<TagLib::Ogg::FLAC::File *>(file) || dynamic_cast<TagLib::FLAC::File *>(file))
        return Codec::Flac;
    const TagLib::AudioProperties *audio = file->audioProperties();
    if (auto *mp4 = dynamic_cast<const TagLib::MP4::Properties *>(audio)) {
        if (mp4->codec() == TagLib::MP4::Properties::AAC)
            return Codec::Aac;
        if (mp4->codec() == TagLib::MP4::Properties::ALAC)
            return Codec::Alac;
    } else if (auto *asf = dynamic_cast<const TagLib::ASF::Properties *>(audio)) {
        if (asf->codec() == TagLib::ASF::Properties::WMA1)
            return Codec::Wma1;
        if (asf->codec() == TagLib::ASF::Properties::WMA2)
            return Codec::Wma2;
        if (asf->codec() == TagLib::ASF::Properties::WMA9Pro)
            return Codec::Wma9Pro;
        if (asf->codec() == TagLib::ASF::Properties::WMA9Lossless)
            return Codec::Wma9Lossless;
    } else if (auto *wavpack = dynamic_cast<const TagLib::WavPack::Properties *>(audio)) {
        *lossless = wavpack->isLossless();
    }
    return Codec::Unknown;
}

// Section 17.5 step 5: empty when the picture cannot be decoded.
QByteArray coverForIpod(const QByteArray &picture)
{
    if (picture.isEmpty() || isBaselineJpeg(picture))
        return picture;
    const QImage image = QImage::fromData(picture);
    if (image.isNull())
        return {};
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    if (!image.convertToFormat(QImage::Format_RGB888).save(&buffer, "JPEG", kConvertArtQuality))
        return {};
    return out;
}

// Section 17.5 steps 4 and 5: the ID3v2.3 tag of the part file.
bool writeTags(const QString &source, const QString &part, const QStringList &grouping)
{
    const QByteArray cover = coverForIpod(library::readEmbeddedPicture(source));
    try {
        TagLib::PropertyMap properties;
        const std::unique_ptr<TagLib::File> original = library::openTagFile(source);
        if (original && original->isValid())
            properties = original->properties();
        for (const char *key : {"WORK", "GROUPING", "CONTENTGROUP", "CONTENT GROUP"})
            properties.erase(key);

        const NativeName name(part);
        TagLib::MPEG::File file(name.get(), false);
        if (!file.isValid())
            return false;
        TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
        tag->setProperties(properties);
        // The tag owns the frames it is given.
        tag->removeFrames("TIT1");
        if (!grouping.isEmpty()) {
            auto *frame = new TagLib::ID3v2::TextIdentificationFrame("TIT1", TagLib::String::UTF16);
            const QByteArray text = grouping.join(QStringLiteral("; ")).toUtf8();
            frame->setText(TagLib::String(text.constData(), TagLib::String::UTF8));
            tag->addFrame(frame);
        }
        tag->removeFrames("APIC");
        if (!cover.isEmpty()) {
            auto *frame = new TagLib::ID3v2::AttachedPictureFrame;
            frame->setMimeType("image/jpeg");
            frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
            frame->setPicture(
                TagLib::ByteVector(cover.constData(), static_cast<unsigned int>(cover.size())));
            tag->addFrame(frame);
        }
        return file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripOthers, TagLib::ID3v2::v3);
    } catch (const std::exception &) {
        return false;
    }
}

// Section 17.5 step 6.
bool isGoodMp3(const QString &path)
{
    try {
        const NativeName name(path);
        const TagLib::MPEG::File file(name.get(), true);
        return file.isValid() && file.audioProperties() &&
               file.audioProperties()->lengthInMilliseconds() > 0;
    } catch (const std::exception &) {
        return false;
    }
}

bool setModified(const QString &path, qint64 modifiedMs)
{
    QFile file(path);
    return file.open(QIODevice::ReadWrite) &&
           file.setFileTime(QDateTime::fromMSecsSinceEpoch(modifiedMs),
                            QFileDevice::FileModificationTime);
}

QString lastLine(const QByteArray &output)
{
    const QString text = QString::fromUtf8(output).trimmed();
    return text.mid(text.lastIndexOf(QLatin1Char('\n')) + 1).trimmed();
}

} // namespace

Converter checkConverter(const QString &program)
{
    QString version;
    QString encoders;
    if (program.isEmpty() || !ask(program, QStringLiteral("-version"), &version) ||
        !ask(program, QStringLiteral("-encoders"), &encoders) ||
        !encoders.contains(QLatin1String(" libmp3lame ")))
        return {};
    return {program, version.section(QLatin1Char('\n'), 0, 0).trimmed()};
}

Converter findConverter()
{
    static QMutex mutex;
    static Converter kept;
    const QMutexLocker lock(&mutex);
    if (kept.found())
        return kept;
    const QString name = QStringLiteral("ffmpeg");
    QString program = QStandardPaths::findExecutable(name);
#ifdef Q_OS_MACOS
    // An app opened from the Finder does not have these in its PATH.
    if (program.isEmpty())
        program = QStandardPaths::findExecutable(
            name, {QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")});
#endif
    kept = checkConverter(program);
    return kept;
}

Probe probeFile(const QString &absolutePath)
{
    Probe probe;
    try {
        const std::unique_ptr<TagLib::File> file = library::openTagFile(absolutePath);
        if (!file || !file->isValid())
            return probe;
        probe.opened = true;
        probe.codec = codecOfFile(file.get(), &probe.lossless);
        if (const TagLib::AudioProperties *audio = file->audioProperties())
            probe.durationMs = audio->lengthInMilliseconds();
    } catch (const std::exception &) {
        return {};
    }
    return probe;
}

bool isBaselineJpeg(const QByteArray &bytes)
{
    if (!bytes.startsWith("\xFF\xD8"))
        return false;
    const auto byteAt = [&bytes](qsizetype at) { return static_cast<unsigned char>(bytes.at(at)); };
    // The segments before the frame: FF, the marker, then a big endian length.
    qsizetype at = 2;
    while (at + 3 < bytes.size() && byteAt(at) == 0xFF) {
        const unsigned char marker = byteAt(at + 1);
        if (marker == 0xFF) { // a fill byte
            ++at;
            continue;
        }
        // C4, C8 and CC are tables, not frames.
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC)
            return marker == 0xC0;
        at += 2 + (byteAt(at + 2) << 8 | byteAt(at + 3));
    }
    return false;
}

ConvertResult convertFile(const Converter &converter, const QString &root,
                          const QString &relativePath, ConvertCache &cache,
                          const ConvertOptions &options)
{
    ConvertResult result;
    if (!converter.found()) {
        result.status = ConvertStatus::NoConverter;
        return result;
    }
    const QString source = QFileInfo(QDir(root).filePath(relativePath)).absoluteFilePath();
    const QFileInfo original(source);
    if (!original.isFile() || !QDir().mkpath(cache.folder()))
        return result;
    const qint64 modified = original.lastModified().toMSecsSinceEpoch();
    result.key = convertKey(relativePath, original.size(), modified);
    const QString part = cache.partPath(result.key);
    const library::TrackInfo info = library::readTrack(source);

    const auto fail = [&result, &part](ConvertStatus status, const QString &error) {
        QFile::remove(part);
        result.status = status;
        result.error = error;
        return result;
    };

    QProcess process;
    process.setStandardOutputFile(QProcess::nullDevice());
    process.start(converter.program, ffmpegArguments(source, part, info.sampleRate, info.channels));
    if (!process.waitForStarted())
        return fail(ConvertStatus::NoConverter, process.errorString());
    QElapsedTimer timer;
    timer.start();
    while (process.state() != QProcess::NotRunning) {
        const bool stopped = options.stop && options.stop();
        if (stopped || timer.elapsed() >= options.timeoutMs) {
            process.kill();
            process.waitForFinished(-1);
            return stopped ? fail(ConvertStatus::Stopped, {})
                           : fail(ConvertStatus::Failed, QStringLiteral("Timed out"));
        }
        process.waitForFinished(kPollMs);
    }
    result.exitCode = process.exitCode();
    const QString error = lastLine(process.readAllStandardError());
    if (process.exitStatus() != QProcess::NormalExit || result.exitCode != 0)
        return fail(ConvertStatus::Failed, error);

    if (!writeTags(source, part, info.grouping) || !isGoodMp3(part) || !setModified(part, modified))
        return fail(ConvertStatus::Failed, error);
    const QString target = cache.filePath(result.key);
    QFile::remove(target);
    if (!QFile::rename(part, target))
        return fail(ConvertStatus::Failed, error);

    result.size = QFileInfo(target).size();
    result.status = ConvertStatus::Done;
    cache.setSize(result.key, result.size);
    cache.setUsed(result.key, QDateTime::currentMSecsSinceEpoch());
    cache.save();
    return result;
}

} // namespace tacetos::sync
