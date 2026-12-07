// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "ipodfiles/filesmodel.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileSystemModel>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QPalette>
#include <QUrl>

namespace tacetos {

using ipodfiles::EntryKind;

namespace {

QString ftr(const char *text)
{
    return QCoreApplication::translate("files", text);
}

QIcon lockIcon()
{
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    const QColor colour = QGuiApplication::palette().color(QPalette::Disabled, QPalette::Text);
    painter.setPen(QPen(colour, 2));
    painter.drawArc(5, 2, 6, 10, 0, 180 * 16);
    painter.fillRect(3, 7, 10, 7, colour);
    painter.end();
    return QIcon::fromTheme(QStringLiteral("object-locked"), QIcon(pixmap));
}

} // namespace

FilesModel::FilesModel(const QString &mountPoint, const QStringList &firmwareFolders,
                       QObject *parent)
    : QSortFilterProxyModel(parent), mount_(QDir::cleanPath(mountPoint)),
      firmwareFolders_(firmwareFolders)
{
    // The C locale compares character codes and ignores the numeric mode.
    if (collator_.locale().language() == QLocale::C)
        collator_.setLocale(QLocale(QLocale::English, QLocale::UnitedStates));
    collator_.setNumericMode(true);
    collator_.setCaseSensitivity(Qt::CaseInsensitive);
    reload();
    sort(0);
}

void FilesModel::reload()
{
    QFileSystemModel *old = source_;
    source_ = new QFileSystemModel(this);
    source_->setReadOnly(true);
    source_->setFilter(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    source_->setRootPath(mount_);
    setSourceModel(source_);
    delete old;
}

QString FilesModel::relativeOf(const QString &absolute) const
{
    const QString prefix = mount_.endsWith(QLatin1Char('/')) ? mount_ : mount_ + QLatin1Char('/');
    return absolute.startsWith(prefix) ? absolute.mid(prefix.size()) : QString();
}

QModelIndex FilesModel::rootIndex() const
{
    return mapFromSource(source_->index(mount_));
}

QModelIndex FilesModel::indexOf(const QString &relativePath) const
{
    return mapFromSource(source_->index(absolutePath(relativePath)));
}

QString FilesModel::relativePath(const QModelIndex &index) const
{
    return index.isValid() ? relativeOf(source_->filePath(mapToSource(index))) : QString();
}

QString FilesModel::absolutePath(const QString &relativePath) const
{
    return relativePath.isEmpty() ? mount_ : QDir(mount_).filePath(relativePath);
}

bool FilesModel::isDir(const QModelIndex &index) const
{
    return source_->isDir(mapToSource(index));
}

qint64 FilesModel::fileSize(const QModelIndex &index) const
{
    return isDir(index) ? 0 : source_->size(mapToSource(index));
}

EntryKind FilesModel::kindOf(const QString &relativePath) const
{
    return relativePath.isEmpty() ? EntryKind::Normal
                                  : ipodfiles::classify(relativePath, firmwareFolders_);
}

void FilesModel::setShowHidden(bool on)
{
    showHidden_ = on;
    invalidate();
}

void FilesModel::setCut(const QStringList &relativePaths)
{
    cut_ = QSet<QString>(relativePaths.begin(), relativePaths.end());
    emit layoutAboutToBeChanged();
    emit layoutChanged();
}

bool FilesModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = source_->index(row, 0, parent);
    const QString relative = relativeOf(source_->filePath(index));
    // The folders above the volume lead to it.
    if (relative.isEmpty())
        return true;
    if (kindOf(relative) == EntryKind::Firmware)
        return false;
    return showHidden_ || !ipodfiles::isHidden(source_->fileInfo(index));
}

bool FilesModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const bool leftDir = source_->isDir(left);
    if (leftDir != source_->isDir(right))
        return sortOrder() == Qt::AscendingOrder ? leftDir : !leftDir;
    if (left.column() == 1 && source_->size(left) != source_->size(right))
        return source_->size(left) < source_->size(right);
    if (left.column() == 2) {
        const QDateTime a = source_->lastModified(left);
        const QDateTime b = source_->lastModified(right);
        if (a != b)
            return a < b;
    }
    return collator_.compare(source_->fileName(left), source_->fileName(right)) < 0;
}

QString FilesModel::sizeText(qint64 bytes)
{
    if (bytes < 1000)
        return QStringLiteral("%1 B").arg(bytes);
    const char *unit = bytes >= 1000000000 ? "GB" : bytes >= 1000000 ? "MB" : "KB";
    const double size = bytes >= 1000000000 ? 1e9 : bytes >= 1000000 ? 1e6 : 1e3;
    return QString::number(static_cast<double>(bytes) / size, 'f', 1) + QLatin1Char(' ') +
           QLatin1String(unit);
}

int FilesModel::columnCount(const QModelIndex &) const
{
    return 3;
}

QVariant FilesModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QSortFilterProxyModel::headerData(section, orientation, role);
    return section == 0 ? ftr("Name") : section == 1 ? ftr("Size") : ftr("Modified");
}

QVariant FilesModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const QModelIndex source = mapToSource(index);
    const QString relative = relativeOf(source_->filePath(source));
    const EntryKind kind = kindOf(relative);
    const bool locked = kind == EntryKind::Protected || kind == EntryKind::AreaFolder;
    if (role == Qt::DisplayRole && index.column() == 1)
        return source_->isDir(source) ? QString() : sizeText(source_->size(source));
    if (role == Qt::DisplayRole && index.column() == 2)
        return QLocale().toString(source_->lastModified(source), QLocale::ShortFormat);
    if (role == Qt::DecorationRole && index.column() == 1)
        return locked ? QVariant(lockIcon()) : QVariant();
    if (role == Qt::ForegroundRole && (locked || cut_.contains(relative)))
        return QGuiApplication::palette().brush(QPalette::Disabled, QPalette::Text);
    if (role == Qt::ToolTipRole) {
        if (kind == EntryKind::Protected)
            return ftr("Used by the iPod. It cannot be changed here.");
        if (kind == EntryKind::AreaFolder)
            return ftr("TacetOS and the iPod need this folder. What is inside can be changed.");
        return {};
    }
    if (role == Qt::AccessibleTextRole && locked && index.column() == 0)
        return ftr("%1, protected").arg(source_->fileName(source));
    return QSortFilterProxyModel::data(index, role);
}

Qt::ItemFlags FilesModel::flags(const QModelIndex &index) const
{
    const Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    return index.isValid() ? flags | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled
                           : Qt::ItemIsDropEnabled;
}

QStringList FilesModel::mimeTypes() const
{
    return {QStringLiteral("text/uri-list")};
}

QMimeData *FilesModel::mimeData(const QModelIndexList &indexes) const
{
    QList<QUrl> urls;
    for (const QModelIndex &index : indexes)
        if (index.column() == 0)
            urls << QUrl::fromLocalFile(source_->filePath(mapToSource(index)));
    auto *data = new QMimeData;
    data->setUrls(urls);
    return data;
}

} // namespace tacetos
