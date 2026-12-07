// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "filecopy.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace tacetos::sync {

CopyEnd copyFile(const FileCopy &copy, CopyFailure &failure)
{
    const QFileInfo target(copy.target);
    const QString partPath =
        target.dir().filePath(QString(kPartPrefix) + target.fileName() + QString(kPartSuffix));
    QFile source(copy.source);
    if (!source.open(QIODevice::ReadOnly)) {
        failure = {QStringLiteral("read"), source.errorString()};
        return CopyEnd::Failed;
    }
    const qint64 size = source.size();
    const QDateTime time = source.fileTime(QFileDevice::FileModificationTime);
    QFile part(partPath);
    if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        failure = {QStringLiteral("write"), part.errorString()};
        return CopyEnd::Failed;
    }
    const auto abandon = [&](CopyEnd end) {
        part.close();
        if (!copy.stillThere || copy.stillThere())
            QFile::remove(partPath);
        return end;
    };
    const auto failed = [&](const QString &step, const QString &error) {
        failure = {step, error};
        return abandon(CopyEnd::Failed);
    };
    qint64 total = 0;
    while (true) {
        if (copy.stop && *copy.stop)
            return abandon(CopyEnd::Stopped);
        const QByteArray data = source.read(copy.chunk);
        if (data.isEmpty()) {
            if (source.error() != QFileDevice::NoError || !source.atEnd())
                return failed(QStringLiteral("read"), source.errorString());
            break;
        }
        const QString injected = copy.failWrite ? copy.failWrite() : QString();
        if (!injected.isEmpty())
            return failed(QStringLiteral("write"), injected);
        if (part.write(data) != data.size())
            return failed(QStringLiteral("write"), part.errorString());
        total += data.size();
        if (copy.written)
            copy.written(data.size());
    }
    if (!part.flush() || !part.setFileTime(time, QFileDevice::FileModificationTime))
        return failed(QStringLiteral("time"), part.errorString());
    part.close();
    if (part.error() != QFileDevice::NoError)
        return failed(QStringLiteral("write"), part.errorString());
    if (!copy.replaced.isEmpty() && !QFile::remove(copy.replaced))
        return failed(QStringLiteral("remove"), QStringLiteral("cannot remove the old file"));
    if (!part.rename(copy.target))
        return failed(QStringLiteral("rename"), part.errorString());
    if (QFileInfo(copy.target).size() != total || total != size)
        return failed(QStringLiteral("size"),
                      QStringLiteral("the size is not the one of the source"));
    return CopyEnd::Ok;
}

} // namespace tacetos::sync
