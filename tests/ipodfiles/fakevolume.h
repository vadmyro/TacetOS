// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <constants.h>
#include <operation.h>

// A fake iPod is a temporary folder (docs/specs/ipod-files.md section 13).

namespace fake {

using namespace tacetos;

inline const QString kFirmware = QString(device::kFirmwareFolder);

inline void write(const QString &path, const QByteArray &data = "data")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
        qFatal("cannot write a fixture");
}

// Every entry below `root`, with the size of the files.
inline QStringList listing(const QString &root)
{
    QStringList out;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        out << QDir(root).relativeFilePath(info.filePath()) +
                   (info.isDir() ? QStringLiteral("/") : QStringLiteral(":%1").arg(info.size()));
    }
    out.sort();
    return out;
}

struct Volume
{
    QTemporaryDir ipod;
    QTemporaryDir computer;

    Volume()
    {
        for (const char *folder : {"Music", "Podcasts", "Audiobooks", "Playlists"})
            QDir().mkpath(at(QString::fromLatin1(folder)));
        write(at(kFirmware + QStringLiteral("/config.cfg")));
        write(at(QStringLiteral("iPod_Control/Music/secret.bin")));
        write(at(QStringLiteral("Music/Zorglub/Quux/one.mp3")), "one");
        write(at(QStringLiteral("Music/Zorglub/Quux/two.mp3")), "twotwo");
        write(at(QStringLiteral("Notes/readme.txt")));
    }

    QString at(const QString &relative) const { return ipod.filePath(relative); }
    QString pc(const QString &relative) const { return computer.filePath(relative); }

    ipodfiles::FilesVolume volume() const
    {
        ipodfiles::FilesVolume v;
        v.mountPoint = ipod.path();
        v.firmwareFolders = {kFirmware};
        v.freeBytes = Q_INT64_C(1) << 34;
        v.clusterSize = 4096;
        return v;
    }
};

inline ipodfiles::FilesOperation op(ipodfiles::OperationKind kind, const QStringList &entries,
                                    const QString &target = {}, const QString &name = {})
{
    ipodfiles::FilesOperation out;
    out.kind = kind;
    (kind == ipodfiles::OperationKind::CopyIn ? out.sources : out.entries) = entries;
    out.target = target;
    out.name = name;
    return out;
}

} // namespace fake
