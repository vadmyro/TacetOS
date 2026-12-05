// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "import.h"

#include "libraryconstants.h"
#include "m3u.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>
#include <algorithm>
#include <journal.h>

namespace tacetos::playlists {

namespace {

struct Source
{
    QString file;      // absolute
    QStringList below; // the subfolders from the folder given
};

// Hidden names and links are left out of a folder, as in the playlist folder.
void collect(const QString &folder, const QStringList &below, QList<Source> *out)
{
    const QFileInfoList entries = QDir(folder).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries) {
        if (entry.fileName().startsWith(u'.') || entry.isSymLink())
            continue;
        if (entry.isDir())
            collect(entry.absoluteFilePath(), below + QStringList{entry.fileName()}, out);
        else if (entry.isFile() && isPlainPlaylistName(entry.fileName()))
            out->append({entry.absoluteFilePath(), below});
    }
}

// A name that follows section 5.2, with `suffix` after it: what is refused becomes `_`.
QString cleanName(const QString &name, const QString &suffix = {})
{
    QString out = name;
    out.truncate(library::kNameMax - suffix.size());
    if (!out.isEmpty() && out.back().isHighSurrogate())
        out.chop(1);
    if (out.isEmpty())
        out = QStringLiteral("_");
    for (QChar &c : out) {
        if (c.unicode() < 32 || c.unicode() == 127 || QStringLiteral("/\\:*?\"<>|").contains(c))
            c = u'_';
    }
    for (qsizetype i = 0; i < out.size() && (out.at(i) == u' ' || out.at(i) == u'.'); ++i)
        out[i] = u'_';
    for (qsizetype i = out.size() - 1; suffix.isEmpty() && i >= 0; --i) {
        if (out.at(i) != u' ' && out.at(i) != u'.')
            break;
        out[i] = u'_';
    }
    return out + suffix;
}

// The folder of the library for the subfolders of a source, made when needed. A folder that is
// there with other letter case is used. Empty when one cannot be made.
QString destination(const QString &root, const QString &folder, const QStringList &below)
{
    if (!QDir().mkpath(root + u'/' + folder))
        return {};
    QString path = folder;
    for (const QString &part : below) {
        const QString name = cleanName(part);
        QDir dir(root + u'/' + path);
        const QStringList folders =
            dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        const auto same = std::find_if(folders.cbegin(), folders.cend(), [&](const QString &f) {
            return f.compare(name, Qt::CaseInsensitive) == 0;
        });
        if (same == folders.cend() && !dir.mkdir(name))
            return {};
        path += u'/' + (same == folders.cend() ? name : *same);
    }
    return path;
}

} // namespace

qsizetype ImportReport::found() const
{
    qsizetype total = 0;
    for (const ImportedPlaylist &playlist : playlists)
        total += playlist.found;
    return total;
}

qsizetype ImportReport::missing() const
{
    qsizetype total = 0;
    for (const ImportedPlaylist &playlist : playlists)
        total += playlist.missing.size();
    return total;
}

ImportReport importPlaylists(const QStringList &sources, const QString &root,
                             const TrackIndex &index, const QString &folder,
                             const ImportHooks &hooks)
{
    // All listed before the first write, so that what is written is never read as a source.
    QList<Source> files;
    for (const QString &source : sources) {
        const QFileInfo info(source);
        if (info.isDir())
            collect(info.absoluteFilePath(), {}, &files);
        else if (isPlainPlaylistName(info.fileName()))
            files.append({info.absoluteFilePath(), {}});
    }

    ImportReport report;
    const auto log = [&](journal::Level level, const QString &text) {
        if (hooks.log)
            hooks.log(level, text);
    };
    const auto fail = [&](const QString &error) {
        ++report.failed;
        log(journal::Level::Error, QStringLiteral("playlist write failed: %1").arg(error));
    };

    for (qsizetype i = 0; i < files.size(); ++i) {
        if (hooks.cancelled && hooks.cancelled()) {
            report.cancelled = true;
            break;
        }
        if (hooks.progress)
            hooks.progress(int(i + 1), int(files.size()));

        const Source &source = files.at(i);
        const QFileInfo info(source.file);
        QFile input(source.file);
        if (!input.open(QIODevice::ReadOnly)) {
            fail(input.errorString());
            continue;
        }
        const QStringList texts = readPlaylistFile(input.readAll()).entries();
        if (texts.isEmpty()) {
            ++report.empty;
            continue;
        }

        ImportedPlaylist imported;
        QList<LibraryEntry> entries;
        for (const QString &text : texts) {
            const Resolution found = resolveEntry(text, info.absolutePath(), root, index);
            entries.append({found.track, text});
            if (found.found())
                ++imported.found;
            else
                imported.missing.append(text);
        }

        const QString target = destination(root, folder, source.below);
        if (target.isEmpty()) {
            fail(QStringLiteral("the folder could not be made"));
            continue;
        }
        const QStringList taken = takenNames(root + u'/' + target);
        QString name = cleanName(info.completeBaseName());
        for (int n = 2; taken.contains(name.toCaseFolded()); ++n)
            name = cleanName(info.completeBaseName(), QStringLiteral(" (%1)").arg(n));
        imported.path = target + u'/' + name + QLatin1String(".m3u8");

        const QByteArray bytes = writeLibraryPlaylist(entries, target);
        QSaveFile output(root + u'/' + imported.path);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() ||
            !output.commit()) {
            fail(output.errorString());
            continue;
        }
        report.playlists.append(imported);
    }

    log(journal::Level::Info,
        QStringLiteral("playlists imported: %1 playlists, %2 found, %3 missing, %4 empty")
            .arg(report.playlists.size())
            .arg(report.found())
            .arg(report.missing())
            .arg(report.empty));
    return report;
}

ImportJob::ImportJob(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<tacetos::playlists::ImportReport>();
    qRegisterMetaType<tacetos::journal::Level>();
}

ImportJob::~ImportJob()
{
    cancel();
    if (m_thread)
        m_thread->wait();
}

bool ImportJob::start(const QStringList &sources, const QString &root, const TrackIndex &index,
                      const QString &folder)
{
    if (m_running)
        return false;
    if (m_thread)
        m_thread->wait();
    m_cancel = false;
    m_running = true;
    m_thread.reset(QThread::create([this, sources, root, index, folder] {
        ImportHooks hooks;
        hooks.progress = [this](int number, int total) { emit progress(number, total); };
        hooks.cancelled = [this] { return m_cancel.load(); };
        hooks.log = [this](journal::Level level, const QString &text) {
            emit logLine(level, text);
        };
        const ImportReport report = importPlaylists(sources, root, index, folder, hooks);
        m_running = false; // before the signal: its receiver may start again
        emit finished(report);
    }));
    m_thread->start();
    return true;
}

void connectToJournal(ImportJob *job, journal::Journal *journal)
{
    QObject::connect(job, &ImportJob::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::playlists
