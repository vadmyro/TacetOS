// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "artisttablemodel.h"

#include "rules.h"

#include <QCoreApplication>
#include <QPalette>

namespace tacetos {

ArtistTableModel::ArtistTableModel(QObject *parent) : QAbstractTableModel(parent)
{
    pending_.line = -1;
}

void ArtistTableModel::setRows(const QList<library::ArtistRow> &rows, const QStringList &genres,
                               const QStringList &languages)
{
    beginResetModel();
    rows_ = rows;
    genres_ = genres;
    languages_ = languages;
    adding_ = false;
    pending_ = library::ArtistRow();
    pending_.line = -1;
    applySearch();
    endResetModel();
}

void ArtistTableModel::setSearch(const QString &text)
{
    beginResetModel();
    search_ = text;
    applySearch();
    endResetModel();
}

void ArtistTableModel::applySearch()
{
    shown_.clear();
    const QString needle = library::normalizeName(search_.trimmed());
    for (int i = 0; i < rows_.size(); ++i) {
        if (needle.isEmpty() || library::normalizeName(rows_[i].name).contains(needle))
            shown_.append(i);
    }
}

int ArtistTableModel::lineAt(int row) const
{
    if (row < 0 || row >= rowCount())
        return -1;
    if (row >= shown_.size())
        return -1;
    return rows_[shown_[row]].line;
}

int ArtistTableModel::rowOfLine(int line) const
{
    for (int i = 0; i < shown_.size(); ++i) {
        if (rows_[shown_[i]].line == line)
            return i;
    }
    return -1;
}

bool ArtistTableModel::beginAdd()
{
    if (adding_)
        return false;
    beginInsertRows({}, shown_.size(), shown_.size());
    adding_ = true;
    pending_ = library::ArtistRow();
    pending_.line = -1;
    endInsertRows();
    return true;
}

void ArtistTableModel::cancelAdd()
{
    if (!adding_)
        return;
    beginRemoveRows({}, shown_.size(), shown_.size());
    adding_ = false;
    endRemoveRows();
}

bool ArtistTableModel::validName(const QString &name)
{
    if (name.isEmpty() || name.startsWith(QLatin1Char('#')))
        return false;
    return !name.contains(QLatin1Char('\t')) && !name.contains(QLatin1Char('\n')) &&
           !name.contains(QLatin1Char('\r'));
}

QString ArtistTableModel::noteText(const library::ArtistRow &row)
{
    QStringList notes;
    for (const library::ArtistNote note : row.notes) {
        switch (note) {
        case library::ArtistNote::NotInLists:
            notes.append(QCoreApplication::translate("library", "%1 is not in your lists")
                             .arg(row.notInLists.join(QStringLiteral(", "))));
            break;
        case library::ArtistNote::NotUsed:
            notes.append(
                QCoreApplication::translate("library", "Not used: an earlier line has this name"));
            break;
        case library::ArtistNote::EdgeSpace:
            notes.append(QCoreApplication::translate("library", "Starts or ends with a space"));
            break;
        }
    }
    return notes.join(QStringLiteral(". "));
}

int ArtistTableModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return shown_.size() + (adding_ ? 1 : 0);
}

int ArtistTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant ArtistTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const bool pending = index.row() >= shown_.size();
    const library::ArtistRow &row = pending ? pending_ : rows_[shown_[index.row()]];
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        switch (index.column()) {
        case NameColumn:
            return row.name;
        case GenreColumn:
            return row.genre;
        case LanguageColumn:
            return row.language;
        case NoteColumn:
            return noteText(row);
        }
    } else if (role == Qt::ForegroundRole && index.column() == NoteColumn) {
        return QPalette().color(QPalette::PlaceholderText);
    } else if (role == Qt::ToolTipRole && index.column() == NoteColumn) {
        return noteText(row);
    }
    return {};
}

bool ArtistTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::EditRole || !index.isValid() || index.column() >= NoteColumn ||
        index.row() >= rowCount())
        return false;
    const QString text = value.toString();
    const bool pending = index.row() >= shown_.size();
    library::ArtistRow row = pending ? pending_ : rows_[shown_[index.row()]];
    switch (index.column()) {
    case NameColumn:
        if (!validName(text))
            return false;
        row.name = text;
        break;
    case GenreColumn:
        if (!genres_.contains(text))
            return false;
        row.genre = text;
        break;
    case LanguageColumn:
        if (!languages_.contains(text))
            return false;
        row.language = text;
        break;
    }
    if (pending) {
        pending_ = row;
        emit dataChanged(index, index);
        if (!row.name.isEmpty() && !row.genre.isEmpty() && !row.language.isEmpty())
            emit addRequested(row.name, row.genre, row.language);
        return true;
    }
    const library::ArtistRow &old = rows_[shown_[index.row()]];
    if (row.name == old.name && row.genre == old.genre && row.language == old.language)
        return false;
    emit editRequested(row.line, row.name, row.genre, row.language);
    return false;
}

Qt::ItemFlags ArtistTableModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags flags = QAbstractTableModel::flags(index);
    if (index.isValid() && index.column() < NoteColumn)
        flags |= Qt::ItemIsEditable;
    return flags;
}

QVariant ArtistTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case NameColumn:
        return QCoreApplication::translate("library", "Name");
    case GenreColumn:
        return QCoreApplication::translate("library", "Genre");
    case LanguageColumn:
        return QCoreApplication::translate("library", "Language");
    case NoteColumn:
        return QCoreApplication::translate("library", "Note");
    }
    return {};
}

} // namespace tacetos
