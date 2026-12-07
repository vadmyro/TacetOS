// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "ipodfiles/entries.h"

#include <QCollator>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStringList>

class QFileSystemModel;

namespace tacetos {

// The tree of `ipod-files.md` sections 3 and 4: the volume, read only, without the firmware
// folders and, unless asked, without the hidden entries.
class FilesModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    FilesModel(const QString &mountPoint, const QStringList &firmwareFolders,
               QObject *parent = nullptr);

    QModelIndex rootIndex() const;
    QModelIndex indexOf(const QString &relativePath) const;
    QString relativePath(const QModelIndex &index) const;
    QString absolutePath(const QString &relativePath) const;
    bool isDir(const QModelIndex &index) const;
    ipodfiles::EntryKind kindOf(const QString &relativePath) const;
    qint64 fileSize(const QModelIndex &index) const;

    bool showHidden() const { return showHidden_; }
    void setShowHidden(bool on);
    // The entries of a Cut, drawn in the secondary style.
    void setCut(const QStringList &relativePaths);
    // Reads the tree again (F5). Every index is invalid afterwards.
    void reload();

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    Qt::DropActions supportedDragActions() const override { return Qt::CopyAction; }

    static QString sizeText(qint64 bytes);

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
    QString relativeOf(const QString &absolute) const;

    QString mount_;
    QStringList firmwareFolders_;
    QFileSystemModel *source_ = nullptr;
    QCollator collator_;
    QSet<QString> cut_;
    bool showHidden_ = false;
};

} // namespace tacetos
