// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "cache.h"
#include "settings.h"

#include <QAbstractTableModel>
#include <QCollator>
#include <QList>
#include <QSortFilterProxyModel>
#include <QString>
#include <QStringList>

namespace tacetos {

class ThumbnailCache;

// The place of a track (docs/specs/library-screens.md section 1): both names exactly as in the
// lists of the settings, the genre only, or nothing.
struct TrackPlace
{
    QString genre;
    QString language;
};

// A track under `Music/<Genre>/<Language>/` has that genre and that language; one under
// `Music/<Genre>/` whose next folder is not a language has the genre only; any other track has
// no place. `path` is relative to the root.
TrackPlace placeOfTrack(const QString &path, const library::LibrarySettings &settings);

// Section 5.2, in the order of the table.
enum class TrackColumn {
    Art,
    Title,
    Artist,
    Album,
    Number,
    Year,
    Time,
    Genre,
    Language,
    Categories,
    AlbumArtist,
    Composer,
    Format,
    Path,
};
inline constexpr int kTrackColumnCount = 14;

// The columns shown when nothing was chosen (section 5.2).
bool columnShownAtFirst(TrackColumn column);
// The title of a column in the header and in the menu of the header (empty for the art).
QString columnTitle(TrackColumn column);
// The name a column has in the settings of the app.
QString columnKey(TrackColumn column);

// The tracks of the cache in the areas `music`, `podcasts` and `audiobooks`, read only
// (section 5.1). A row is one track; the order of the rows is the order of section 5.3 at first.
class TrackModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Role {
        PathRole = Qt::UserRole + 1, // the path relative to the root
        UnreadableRole,              // the track cannot be read
        UnknownCategoryRole,         // a category of the track is not in the settings
    };

    explicit TrackModel(QObject *parent = nullptr);

    // The cache file and the lists of the settings, given before `reload`.
    void setCacheFile(const QString &file) { cacheFile_ = file; }
    void setSettings(const library::LibrarySettings &settings);
    const library::LibrarySettings &settings() const { return settings_; }

    // Section 6: where the pictures of the art column come from, and the root the paths of the
    // rows are relative to. Without a cache the art column shows nothing.
    void setThumbnails(ThumbnailCache *cache, const QString &root);

    // Reads every row again with a connection of its own. False when the cache cannot be
    // opened: the rows stay as they were.
    bool reload();

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    const library::CachedTrack &track(int row) const { return rows_.at(row).track; }
    const TrackPlace &place(int row) const { return rows_.at(row).place; }
    int rowOfPath(const QString &path) const;

    // The text of a cell, as shown.
    QString text(int row, TrackColumn column) const;
    // The number a numeric column sorts by (`Number`, `Year`, `Time`); 0 is empty.
    qint64 number(int row, TrackColumn column) const;
    static bool isNumeric(TrackColumn column);
    // The order of section 5.3 when nothing is chosen, and to break every tie.
    bool defaultLess(int left, int right) const;
    // The text comparison of the screen: letter case ignored, numbers in numeric order.
    int compareText(const QString &left, const QString &right) const;

    // The size in bytes of the rows given.
    qint64 totalSize(const QList<int> &rows) const;

    // Section 5.4: title, artist, album artist, album, composer and file name, normalised.
    const QStringList &searchFields(int row) const { return rows_.at(row).searchFields; }
    // Section 5.5: the categories of the tracks that the settings do not know (letter case
    // folded, the first spelling met), in the order of the screen.
    QStringList foundCategories() const { return foundCategories_; }

private:
    struct Row
    {
        library::CachedTrack track;
        TrackPlace place;
        QStringList searchFields;
        bool unknownCategory = false;
    };

    QString lookedUpName(const Row &row) const;
    bool rowLess(const Row &a, const Row &b) const;

    QString cacheFile_;
    ThumbnailCache *thumbnails_ = nullptr;
    QString root_;
    library::LibrarySettings settings_;
    QList<Row> rows_;
    QStringList foundCategories_;
    QCollator collator_;
};

// The search, the three filters and the order of the list (sections 5.3 to 5.5).
class TrackFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    // What a filter keeps. `All` keeps everything; `None` the rows without a place or category.
    enum class Mode { All, Entry, None };
    struct Filter
    {
        Mode mode = Mode::All;
        QString name;
    };

    explicit TrackFilterModel(QObject *parent = nullptr);

    TrackModel *trackModel() const { return source_; }
    void setTrackModel(TrackModel *model);

    // The text cut into words, compared with the normalisation of `rules.h`.
    void setSearch(const QString &text);
    void setGenre(const Filter &filter);
    void setLanguage(const Filter &filter);
    void setCategory(const Filter &filter);
    bool filtering() const;
    void clearFilters();

    // The path of the track of a row of the proxy.
    QString pathAt(int row) const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &parent) const override;
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
    void refilter();

    TrackModel *source_ = nullptr;
    QStringList words_;
    Filter genre_;
    Filter language_;
    Filter category_;
};

} // namespace tacetos
