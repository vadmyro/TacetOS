// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QString>
#include <QStringList>
#include <algorithm>

// What the sort and the placing share (docs/specs/library-rules.md sections 7 to 10): the
// names of the folders and files already on the disk, the join of a relative path and the
// cover art copy.

namespace tacetos::library {

// The non-empty parts joined with `/`.
QString joinPath(const QStringList &parts);

// Section 10: when `albumFolder` has no `cover.jpg`, the first of the seven names found in
// `sourceFolder` (letter case matters) is copied there. Gives whether a copy was made.
bool copyCover(const QString &sourceFolder, const QString &albumFolder);

// What is in the folders of the destination, read once, plus what the plan adds. Folders are
// found again whatever their letter case (Q8) and file names too (Q9).
class Layout
{
public:
    explicit Layout(const QString &root) : m_root(root) {}

    // The name to use for the folder `name` under `parent` (relative, in its real case): the
    // one that exists with the same letters, the first in the order of the names when
    // several do, or `name` itself, remembered for the next file.
    QString folder(const QString &parent, const QString &name)
    {
        Listing &list = listing(parent);
        if (list.folders.contains(name))
            return name;
        const QString key = name.toCaseFolded();
        for (const QString &known : std::as_const(list.folders)) {
            if (known.toCaseFolded() == key)
                return known;
        }
        list.folders.append(name);
        return name;
    }

    // The name of the file under `dir` that `name` would collide with, empty when none.
    QString takenFile(const QString &dir, const QString &name)
    {
        const Listing &list = listing(dir);
        return list.files.value(name.toCaseFolded());
    }

    void addFile(const QString &dir, const QString &name)
    {
        Listing &list = listing(dir);
        const QString key = name.toCaseFolded();
        if (!list.files.contains(key))
            list.files.insert(key, name);
    }

private:
    struct Listing
    {
        QStringList folders;
        QHash<QString, QString> files; // case folded name > name
    };

    Listing &listing(const QString &dir)
    {
        auto found = m_listings.find(dir);
        if (found != m_listings.end())
            return found.value();
        Listing list;
        const QFileInfoList entries = QDir(m_root + QLatin1Char('/') + dir)
                                          .entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                             QDir::Hidden | QDir::System,
                                                         QDir::NoSort);
        QStringList names;
        for (const QFileInfo &entry : entries)
            names.append(entry.fileName());
        std::sort(names.begin(), names.end());
        for (const QString &name : std::as_const(names)) {
            if (QFileInfo(m_root + QLatin1Char('/') + dir + QLatin1Char('/') + name).isDir()) {
                list.folders.append(name);
            } else {
                const QString key = name.toCaseFolded();
                if (!list.files.contains(key))
                    list.files.insert(key, name);
            }
        }
        return m_listings.insert(dir, list).value();
    }

    QString m_root;
    QHash<QString, Listing> m_listings;
};

} // namespace tacetos::library
