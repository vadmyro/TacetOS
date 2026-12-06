// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QFileInfo>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <functional>

// What an import takes from its sources (docs/specs/import.md sections 3, 4 and 6.2). Only
// reads: folders are listed and zip directories read, nothing is written.
namespace tacetos::import {

// Section 3, by the extension of a name, in any letter case.
enum class FileKind {
    Audio,    // one of the 15 of library.md section 3
    Zip,      // `zip`
    Picture,  // `jpg`, `jpeg`, `png`
    List,     // `csv`, `tsv`, `txt`
    Playlist, // `m3u`, `m3u8`
    Other,
};

FileKind fileKind(const QString &fileName);

// A name that starts with `.`.
bool isHiddenName(const QString &name);

enum class ImportOrigin {
    Drop,
    Dialog,
    Watched,
};

// `drop`, `dialog`, `watched`.
QString importOriginName(ImportOrigin origin);

// One file the run writes into the inbox.
struct PlannedFile
{
    QString source;      // the absolute path of the file, or of its zip
    QString entry;       // the name of the entry in the zip, empty for a file
    QString target;      // relative to the root, with '/': `To Add/...`
    qint64 size = 0;     // bytes
    qint64 modified = 0; // milliseconds since 1970 UTC, 0 when not known
    bool audio = false;  // false: a picture that goes with its audio
};

// What one source gives.
struct PlannedSource
{
    QString path;                    // absolute, cleaned
    FileKind kind = FileKind::Audio; // Audio for a file alone, Zip, or Other for a folder
    bool folder = false;
    QString inboxEntry;       // relative to the root: `To Add/<name>` (a file or a folder)
    QList<PlannedFile> files; // in the order of their path in the source (Q5)
    QStringList folders;      // folder sources: the folders walked, absolute, the source first
    bool onIpod = false;      // on the music volume of an iPod: copied even when moving
    int skipped = 0;          // files and entries of this source not taken
};

// A zip that gave nothing to take.
struct SkippedArchive
{
    QString path;
    QString error; // the refusal of the reader, or empty when it held nothing to take
};

// A zip of lists (section 4): its `.csv` entries, for To find.
struct ListArchive
{
    QString path;
    QStringList entries;
};

struct ImportPlan
{
    QString refusal; // empty, or `inside-library`
    QList<PlannedSource> sources;
    QStringList lists; // list files given as sources, absolute
    QList<ListArchive> listArchives;
    QStringList playlists; // playlist files given as sources, absolute
    QStringList gone;      // sources that do not exist
    QList<SkippedArchive> skippedArchives;
    int skipped = 0;        // files and entries not taken, and zips with nothing to take
    int skippedFolders = 0; // folders that could not be opened
    int waiting = 0;        // files left by `settled` (the watched folder)

    int fileCount() const;
    int zipCount() const;
    qint64 bytes() const; // the sum of the sizes of the files to take
};

struct ImportContext
{
    QString root; // the root of the library
    QStringList ipodMounts;
    ImportOrigin origin = ImportOrigin::Drop;
    // The watched folder only: false leaves a file that is still being written (section 10),
    // counted in `waiting`. Every file is taken when empty.
    std::function<bool(const QFileInfo &)> settled;
    // Asked between sources and folders: true ends the plan early, with what it has.
    std::function<bool()> stop;
};

// Sections 3, 4 and 6.2. `sources` are absolute paths. For the watched folder (`origin`
// `Watched`), `sources` holds the watched folder alone, and its entries are the sources.
ImportPlan planImport(const QStringList &sources, const ImportContext &context);

// Section 6.2: `name` or `name (2)`, `name (3)`... not in `taken` (case folded names), before
// the extension of a file. The name given is added to `taken`.
QString uniqueName(const QString &name, bool folder, QSet<QString> &taken);

} // namespace tacetos::import
