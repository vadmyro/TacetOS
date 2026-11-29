// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artistfile.h"

#include <QAbstractTableModel>
#include <QList>
#include <QString>
#include <QStringList>

namespace tacetos {

// The rows of the artist table (docs/specs/library-screens.md section 10.5): Name, Genre,
// Language and a note. The model never writes: an edit is asked from the page through a signal,
// which runs the job and gives the rows again.
class ArtistTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column { NameColumn, GenreColumn, LanguageColumn, NoteColumn, ColumnCount };

    explicit ArtistTableModel(QObject *parent = nullptr);

    // The rows of the file against the lists. A row added and not written is dropped.
    void setRows(const QList<library::ArtistRow> &rows, const QStringList &genres,
                 const QStringList &languages);
    // The search of section 10.5: the rows whose name holds the text after normalisation.
    void setSearch(const QString &text);
    QString search() const { return search_; }

    const QStringList &genres() const { return genres_; }
    const QStringList &languages() const { return languages_; }

    // The position in the file of a row, -1 for the row being added.
    int lineAt(int row) const;
    int rowOfLine(int line) const;
    // The rows of the file, whatever the search shows.
    int totalRows() const { return rows_.size(); }

    // Section 10.5, Add: a row at the end with its Name cell to fill. False when one is open.
    bool beginAdd();
    bool adding() const { return adding_; }
    void cancelAdd();

    // A name that the table accepts: not empty, no TAB or line break, not starting with `#`.
    static bool validName(const QString &name);
    // The text of a note (section 10.5).
    static QString noteText(const library::ArtistRow &row);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

signals:
    // A cell changed: the page checks, asks, and runs the job. The cell keeps its old value
    // until the rows come back.
    void editRequested(int line, const QString &name, const QString &genre,
                       const QString &language);
    // The row being added has its three cells.
    void addRequested(const QString &name, const QString &genre, const QString &language);

private:
    void applySearch();

    QList<library::ArtistRow> rows_; // all rows of the file
    QList<int> shown_;               // indexes in `rows_` of the rows the search keeps
    QStringList genres_;
    QStringList languages_;
    QString search_;
    bool adding_ = false;
    library::ArtistRow pending_;
};

} // namespace tacetos
