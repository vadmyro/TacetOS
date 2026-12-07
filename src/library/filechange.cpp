// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "filechange.h"

#include "artistfile.h"
#include "libraryconstants.h"
#include "placing.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace tacetos::library {

namespace {

const QLatin1String kArtistsFile("Artists.tsv");
const QLatin1String kCopySuffix(".tacetos-part");

QString nameOf(const QString &path)
{
    return path.section(QLatin1Char('/'), -1);
}

// The folder of `path` holds an entry with its name, without regard to letter case.
bool taken(const QString &path)
{
    const QFileInfo info(path);
    const QStringList names =
        QDir(info.path())
            .entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    return names.contains(info.fileName(), Qt::CaseInsensitive);
}

bool copyEntry(const QString &source, const QString &target)
{
    const QFileInfo from(source);
    if (from.isDir()) {
        if (!QDir().mkpath(target))
            return false;
        const QFileInfoList inside =
            QDir(source).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
        for (const QFileInfo &info : inside) {
            if (!copyEntry(info.filePath(), target + QLatin1Char('/') + info.fileName()))
                return false;
        }
        return true;
    }
    const QString part = target + kCopySuffix;
    QFile::remove(part);
    if (!QDir().mkpath(QFileInfo(target).path()) || !QFile::copy(source, part))
        return false;
    // The time is kept: the next sync compares it (`sync.md` section 4.2).
    QFile file(part);
    // A read-only source gives a read-only copy.
    file.setPermissions(file.permissions() | QFileDevice::WriteOwner);
    const bool timed = file.open(QIODevice::ReadWrite) &&
                       file.setFileTime(from.lastModified(), QFileDevice::FileModificationTime);
    file.close();
    if (!timed || !QFile::rename(part, target)) {
        QFile::remove(part);
        return false;
    }
    return true;
}

bool renameEntry(const QString &from, const QString &to)
{
    if (!QDir().mkpath(QFileInfo(to).path()))
        return false;
    if (from.compare(to, Qt::CaseInsensitive) != 0)
        return QDir().rename(from, to);
    // A change of letter case only (`library-screens.md` section 10.3.1).
    const QString temporary = from + kRenameTemporarySuffix;
    return QDir().rename(from, temporary) && QDir().rename(temporary, to);
}

} // namespace

FileChangeReport runFileChange(const QString &root, LibraryCache &cache,
                               const LibraryFileChange &change, const FileChangeHooks &hooks)
{
    FileChangeReport report;
    report.entries = change.entries;
    const auto absolute = [&root](const QString &path) { return root + QLatin1Char('/') + path; };
    const auto refuse = [&report](const char *reason, const QString &name = {}) {
        report.refusal = QLatin1String(reason);
        report.name = name;
        return report;
    };
    const auto step = [&hooks](const char *name) {
        return !hooks.step || hooks.step(QLatin1String(name));
    };

    for (const FileStep &s : change.steps) {
        if (s.kind == FileStepKind::Rename || s.kind == FileStepKind::Trash) {
            if (!QFileInfo::exists(absolute(s.source)))
                return refuse("gone", nameOf(s.source));
        } else if (s.kind == FileStepKind::Copy && !QFileInfo::exists(s.source)) {
            return refuse("gone", nameOf(s.source));
        }
        const bool caseOnly =
            s.kind == FileStepKind::Rename && s.source.compare(s.target, Qt::CaseInsensitive) == 0;
        if ((s.kind == FileStepKind::Rename || s.kind == FileStepKind::Copy) && !caseOnly &&
            taken(absolute(s.target))) {
            return refuse("exists", nameOf(s.target));
        }
    }

    if (change.kind == LibraryFileChange::Kind::Artist) {
        if (LibrarySettings::load(root).status == LibrarySettings::Status::Broken)
            return refuse("broken-settings");
        if ((change.settingsStamp && *change.settingsStamp != stampOf(root, kSettingsFile)) ||
            (change.artistsStamp && *change.artistsStamp != stampOf(root, kArtistsFile))) {
            return refuse("artist-table-changed");
        }
        QFile read(absolute(kArtistsFile));
        if (!read.open(QIODevice::ReadOnly))
            return refuse("artist-table-changed");
        ArtistFile table = ArtistFile::fromBytes(read.readAll());
        read.close();
        const QList<ArtistEntry> entries = table.entries();
        if (change.artistLine < 0 || change.artistLine >= entries.size())
            return refuse("artist-table-changed");
        const ArtistEntry &entry = entries.at(change.artistLine);
        QSaveFile file(absolute(kArtistsFile));
        if (!step("artists-file") || !table.edit(entry.line, entry.name, change.artistPlace) ||
            !file.open(QIODevice::WriteOnly) || file.write(table.toBytes()) < 0 || !file.commit()) {
            report.stopped = QStringLiteral("artists-file");
            report.failed = 1;
            return report;
        }
        if (!step("placing")) {
            report.stopped = QStringLiteral("placing");
            report.failed = 1;
            return report;
        }
        const PlacingReport placing = runPlacing(root, cache, change.artistTracks, hooks.placing);
        if (placing.refused() || !placing.failedFiles.isEmpty()) {
            report.stopped = QStringLiteral("placing");
            report.failed = qMax(1, int(placing.failedFiles.size()));
        }
        return report;
    }

    for (const FileStep &s : change.steps) {
        const char *what = "folder";
        bool ok = false;
        switch (s.kind) {
        case FileStepKind::MakeFolder:
            ok = step(what) && QDir().mkpath(absolute(s.target));
            break;
        case FileStepKind::Rename:
            what = "rename";
            ok = step(what) && renameEntry(absolute(s.source), absolute(s.target));
            break;
        case FileStepKind::Trash:
            what = "trash";
            ok = step(what) && (hooks.trash ? hooks.trash(absolute(s.source))
                                            : QFile::moveToTrash(absolute(s.source)));
            break;
        case FileStepKind::Copy:
            what = "copy";
            ok = step(what) && copyEntry(s.source, absolute(s.target));
            break;
        }
        if (!ok) {
            report.stopped = QLatin1String(what);
            report.name = nameOf(s.source.isEmpty() ? s.target : s.source);
            report.failed = 1;
            break;
        }
    }
    return report;
}

} // namespace tacetos::library
