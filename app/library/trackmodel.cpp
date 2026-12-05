// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/trackmodel.h"

#include "library/thumbnails.h"
#include "libraryconstants.h"
#include "rules.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeData>
#include <QPalette>
#include <QRegularExpression>
#include <algorithm>
#include <optional>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

bool containsNoCase(const QStringList &list, const QString &name)
{
    return std::any_of(list.begin(), list.end(), [&](const QString &entry) {
        return entry.compare(name, Qt::CaseInsensitive) == 0;
    });
}

QString twoDigits(int number)
{
    return QStringLiteral("%1").arg(number, 2, 10, QLatin1Char('0'));
}

QString timeText(qint64 durationMs)
{
    const qint64 seconds = durationMs / 1000;
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds / 60) % 60;
    const qint64 rest = seconds % 60;
    if (hours > 0)
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(rest, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(minutes).arg(rest, 2, 10, QLatin1Char('0'));
}

bool lossless(const QString &format)
{
    static const QStringList formats = {QStringLiteral("flac"), QStringLiteral("wav"),
                                        QStringLiteral("aif"),  QStringLiteral("aiff"),
                                        QStringLiteral("ape"),  QStringLiteral("wv")};
    return formats.contains(format);
}

QString fileTitle(const QString &path)
{
    return QFileInfo(path).completeBaseName();
}

} // namespace

bool columnShownAtFirst(TrackColumn column)
{
    switch (column) {
    case TrackColumn::AlbumArtist:
    case TrackColumn::Composer:
    case TrackColumn::Format:
    case TrackColumn::Path:
        return false;
    default:
        return true;
    }
}

QString columnTitle(TrackColumn column)
{
    switch (column) {
    case TrackColumn::Art:
        return QString();
    case TrackColumn::Title:
        return ltr("Title");
    case TrackColumn::Artist:
        return ltr("Artist");
    case TrackColumn::Album:
        return ltr("Album");
    case TrackColumn::Number:
        return ltr("#");
    case TrackColumn::Year:
        return ltr("Year");
    case TrackColumn::Time:
        return ltr("Time");
    case TrackColumn::Genre:
        return ltr("Genre");
    case TrackColumn::Language:
        return ltr("Language");
    case TrackColumn::Categories:
        return ltr("Categories");
    case TrackColumn::AlbumArtist:
        return ltr("Album artist");
    case TrackColumn::Composer:
        return ltr("Composer");
    case TrackColumn::Format:
        return ltr("Format");
    case TrackColumn::Path:
        return ltr("Path");
    }
    return QString();
}

QString columnKey(TrackColumn column)
{
    static const char *const keys[] = {
        "art",   "title",    "artist",     "album",       "number",   "year",   "time",
        "genre", "language", "categories", "albumArtist", "composer", "format", "path"};
    return QString::fromLatin1(keys[static_cast<int>(column)]);
}

TrackModel::TrackModel(QObject *parent) : QAbstractTableModel(parent)
{
    collator_.setLocale(QLocale());
    collator_.setCaseSensitivity(Qt::CaseInsensitive);
    collator_.setNumericMode(true);
}

void TrackModel::setSettings(const LibrarySettings &settings)
{
    settings_ = settings;
}

bool TrackModel::reload()
{
    LibraryCache cache;
    if (!cache.openReader(cacheFile_))
        return false;
    QList<CachedTrack> all;
    for (const char *area : {"music", "podcasts", "audiobooks"})
        all += cache.tracks(QString::fromLatin1(area));

    QList<Row> rows;
    rows.reserve(all.size());
    QStringList found;
    QStringList foundFolded;
    for (const CachedTrack &track : all) {
        Row row;
        row.track = track;
        row.place = placeOfTrack(track.path, settings_);
        const TrackInfo &info = track.info;
        for (const QString &category : info.grouping) {
            if (containsNoCase(settings_.categories, category))
                continue;
            row.unknownCategory = true;
            const QString folded = category.toCaseFolded();
            if (!foundFolded.contains(folded)) {
                foundFolded.append(folded);
                found.append(category);
            }
        }
        row.searchFields = {
            normalizeName(info.title),       normalizeName(info.artist),
            normalizeName(info.albumArtist), normalizeName(info.album),
            normalizeName(info.composer),    normalizeName(QFileInfo(track.path).fileName())};
        rows.append(row);
    }
    std::sort(found.begin(), found.end(),
              [this](const QString &a, const QString &b) { return compareText(a, b) < 0; });

    beginResetModel();
    rows_ = rows;
    foundCategories_ = found;
    std::stable_sort(rows_.begin(), rows_.end(),
                     [this](const Row &x, const Row &y) { return rowLess(x, y); });
    endResetModel();
    return true;
}

QString TrackModel::lookedUpName(const Row &row) const
{
    return sortingArtist(row.track.info.albumArtist, row.track.info.artist);
}

int TrackModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

int TrackModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : kTrackColumnCount;
}

void TrackModel::setThumbnails(ThumbnailCache *cache, const QString &root)
{
    root_ = root;
    if (cache == thumbnails_)
        return;
    if (thumbnails_)
        disconnect(thumbnails_, nullptr, this, nullptr);
    thumbnails_ = cache;
    if (!thumbnails_)
        return;
    // A thumbnail that is ready changes the picture of its row and nothing else.
    connect(thumbnails_, &ThumbnailCache::thumbnailReady, this,
            [this](const QString &absolutePath, int px) {
                const QString prefix = root_ + QLatin1Char('/');
                if (px != kThumbListPx || !absolutePath.startsWith(prefix))
                    return;
                const int row = rowOfPath(absolutePath.mid(prefix.size()));
                if (row < 0)
                    return;
                const QModelIndex index = this->index(row, int(TrackColumn::Art));
                emit dataChanged(index, index, {Qt::DecorationRole});
            });
}

int TrackModel::rowOfPath(const QString &path) const
{
    for (int i = 0; i < rows_.size(); ++i) {
        if (rows_.at(i).track.path == path)
            return i;
    }
    return -1;
}

bool TrackModel::isNumeric(TrackColumn column)
{
    return column == TrackColumn::Number || column == TrackColumn::Year ||
           column == TrackColumn::Time;
}

qint64 TrackModel::number(int row, TrackColumn column) const
{
    const TrackInfo &info = rows_.at(row).track.info;
    if (info.status != ReadStatus::Ok)
        return 0;
    switch (column) {
    case TrackColumn::Number: {
        // As shown: the disc first when it is greater than 1, then the track.
        const int track = parseNumber(info.track).value_or(0);
        const int disc = parseNumber(info.disc).value_or(0);
        if (track == 0)
            return 0;
        return disc > 1 ? qint64(disc) * 100000 + track : track;
    }
    case TrackColumn::Year:
        return info.year;
    case TrackColumn::Time:
        return info.durationMs;
    default:
        return 0;
    }
}

QString TrackModel::text(int row, TrackColumn column) const
{
    const Row &r = rows_.at(row);
    const TrackInfo &info = r.track.info;
    const QString name = QFileInfo(r.track.path).fileName();
    if (info.status != ReadStatus::Ok) {
        // Section 5.2: a track that cannot be read shows its file name and nothing else.
        if (column == TrackColumn::Title)
            return name;
        if (column == TrackColumn::Artist)
            return ltr("Cannot be read");
        return QString();
    }
    switch (column) {
    case TrackColumn::Art:
        return QString();
    case TrackColumn::Title:
        return info.title.isEmpty() ? fileTitle(r.track.path) : info.title;
    case TrackColumn::Artist:
        return info.artist;
    case TrackColumn::Album:
        return info.album;
    case TrackColumn::Number: {
        const std::optional<int> track = parseNumber(info.track);
        if (!track)
            return QString();
        const int disc = parseNumber(info.disc).value_or(0);
        const QString number = twoDigits(*track);
        return disc > 1 ? QStringLiteral("%1-%2").arg(disc).arg(number) : number;
    }
    case TrackColumn::Year:
        return info.year > 0 ? QString::number(info.year) : QString();
    case TrackColumn::Time:
        return info.durationMs > 0 ? timeText(info.durationMs) : QString();
    case TrackColumn::Genre:
        return r.place.genre;
    case TrackColumn::Language:
        return r.place.language;
    case TrackColumn::Categories:
        return info.grouping.join(QStringLiteral(", "));
    case TrackColumn::AlbumArtist:
        return info.albumArtist;
    case TrackColumn::Composer:
        return info.composer;
    case TrackColumn::Format: {
        QString format = r.track.format.toUpper();
        if (!format.isEmpty() && info.bitrateKbps > 0 && !lossless(r.track.format))
            format += QLatin1Char(' ') + QString::number(info.bitrateKbps);
        return format;
    }
    case TrackColumn::Path:
        return r.track.path;
    }
    return QString();
}

QVariant TrackModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size() || index.column() < 0 ||
        index.column() >= kTrackColumnCount)
        return QVariant();
    const auto column = static_cast<TrackColumn>(index.column());
    const Row &row = rows_.at(index.row());
    const TrackInfo &info = row.track.info;
    switch (role) {
    case Qt::DisplayRole:
        return text(index.row(), column);
    case Qt::DecorationRole:
        if (column != TrackColumn::Art || !thumbnails_)
            return QVariant();
        // Section 6.1: a track that cannot be read has the placeholder and no request.
        if (info.status != ReadStatus::Ok)
            return thumbnails_->placeholder(kThumbListPx);
        return thumbnails_->thumbnail(root_ + QLatin1Char('/') + row.track.path, info.art,
                                      kThumbListPx);
    case Qt::AccessibleTextRole:
        // Section 11: a row is read as its title, artist and album.
        return QStringList{text(index.row(), TrackColumn::Title),
                           text(index.row(), TrackColumn::Artist),
                           text(index.row(), TrackColumn::Album)}
            .join(QStringLiteral(", "));
    case Qt::ForegroundRole:
        // Section 5.2: "Cannot be read" is in `text-secondary`.
        if (column == TrackColumn::Artist && info.status != ReadStatus::Ok)
            return QGuiApplication::palette().color(QPalette::PlaceholderText);
        return QVariant();
    case Qt::FontRole:
        if (column == TrackColumn::Categories && row.unknownCategory) {
            QFont font;
            font.setItalic(true);
            return font;
        }
        return QVariant();
    case Qt::TextAlignmentRole:
        if (isNumeric(column) && column != TrackColumn::Number)
            return QVariant(Qt::AlignRight | Qt::AlignVCenter);
        return QVariant(Qt::AlignLeft | Qt::AlignVCenter);
    case PathRole:
        return row.track.path;
    case UnreadableRole:
        return row.track.info.status != ReadStatus::Ok;
    case UnknownCategoryRole:
        return row.unknownCategory;
    default:
        return QVariant();
    }
}

QVariant TrackModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || section < 0 || section >= kTrackColumnCount)
        return QAbstractTableModel::headerData(section, orientation, role);
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
        return columnTitle(static_cast<TrackColumn>(section));
    return QVariant();
}

int TrackModel::compareText(const QString &left, const QString &right) const
{
    return collator_.compare(left, right);
}

bool TrackModel::defaultLess(int left, int right) const
{
    return rowLess(rows_.at(left), rows_.at(right));
}

bool TrackModel::rowLess(const Row &a, const Row &b) const
{
    const QString nameA = lookedUpName(a);
    const QString nameB = lookedUpName(b);
    if (nameA.isEmpty() != nameB.isEmpty())
        return nameB.isEmpty();
    if (int c = compareText(nameA, nameB))
        return c < 0;
    if (int c = compareText(a.track.info.album, b.track.info.album))
        return c < 0;
    const int discA = parseNumber(a.track.info.disc).value_or(0);
    const int discB = parseNumber(b.track.info.disc).value_or(0);
    if (discA != discB)
        return discA < discB;
    const int trackA = parseNumber(a.track.info.track).value_or(0);
    const int trackB = parseNumber(b.track.info.track).value_or(0);
    if (trackA != trackB)
        return trackA < trackB;
    return a.track.path < b.track.path;
}

qint64 TrackModel::totalSize(const QList<int> &rows) const
{
    qint64 total = 0;
    for (int row : rows) {
        if (row >= 0 && row < rows_.size())
            total += rows_.at(row).track.info.size;
    }
    return total;
}

Qt::ItemFlags TrackFilterModel::flags(const QModelIndex &index) const
{
    const Qt::ItemFlags own = QSortFilterProxyModel::flags(index);
    return index.isValid() ? own | Qt::ItemIsDragEnabled : own;
}

QStringList TrackFilterModel::mimeTypes() const
{
    return {QStringLiteral("application/x-tacetos-tracks")};
}

QMimeData *TrackFilterModel::mimeData(const QModelIndexList &indexes) const
{
    // In the order of the screen, one line per track.
    QMap<int, QString> rows;
    for (const QModelIndex &index : indexes)
        rows.insert(index.row(), index.data(TrackModel::PathRole).toString());
    if (rows.isEmpty())
        return nullptr;
    auto *data = new QMimeData;
    data->setData(mimeTypes().first(), QStringList(rows.values()).join(u'\n').toUtf8());
    return data;
}

TrackFilterModel::TrackFilterModel(QObject *parent) : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
}

void TrackFilterModel::setTrackModel(TrackModel *model)
{
    source_ = model;
    setSourceModel(model);
}

// `invalidateFilter` is the call of every Qt 6 version the CI builds with; the newer pair that
// replaces it does not exist in the older ones.
void TrackFilterModel::refilter()
{
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    invalidateFilter();
    QT_WARNING_POP
}

void TrackFilterModel::setSearch(const QString &text)
{
    QStringList words;
    for (const QString &word :
         text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        words.append(normalizeName(word));
    if (words == words_)
        return;
    words_ = words;
    refilter();
}

void TrackFilterModel::setGenre(const Filter &filter)
{
    genre_ = filter;
    refilter();
}

void TrackFilterModel::setLanguage(const Filter &filter)
{
    language_ = filter;
    refilter();
}

void TrackFilterModel::setCategory(const Filter &filter)
{
    category_ = filter;
    refilter();
}

bool TrackFilterModel::filtering() const
{
    return !words_.isEmpty() || genre_.mode != Mode::All || language_.mode != Mode::All ||
           category_.mode != Mode::All;
}

void TrackFilterModel::clearFilters()
{
    words_.clear();
    genre_ = language_ = category_ = Filter();
    refilter();
}

QString TrackFilterModel::pathAt(int row) const
{
    return data(index(row, 0), TrackModel::PathRole).toString();
}

bool TrackFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &) const
{
    if (!source_ || sourceRow < 0 || sourceRow >= source_->rowCount())
        return false;
    const TrackPlace &place = source_->place(sourceRow);
    const auto passes = [](const Filter &filter, const QString &value) {
        switch (filter.mode) {
        case Mode::All:
            return true;
        case Mode::None:
            return value.isEmpty();
        case Mode::Entry:
            return value == filter.name;
        }
        return true;
    };
    if (!passes(genre_, place.genre) || !passes(language_, place.language))
        return false;
    if (category_.mode != Mode::All) {
        const QStringList &categories = source_->track(sourceRow).info.grouping;
        if (category_.mode == Mode::None) {
            if (!categories.isEmpty())
                return false;
        } else if (!containsNoCase(categories, category_.name)) {
            return false;
        }
    }
    const QStringList &fields = source_->searchFields(sourceRow);
    for (const QString &word : words_) {
        const bool found = std::any_of(fields.begin(), fields.end(),
                                       [&](const QString &field) { return field.contains(word); });
        if (!found)
            return false;
    }
    return true;
}

bool TrackFilterModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const int a = left.row();
    const int b = right.row();
    const auto column = static_cast<TrackColumn>(left.column());
    // The proxy turns `lessThan` round for a descending order. Empty values stay last in
    // both directions, and ties keep the order of section 5.3 in both directions.
    const bool descending = sortOrder() == Qt::DescendingOrder;
    const auto tie = [&] {
        const bool less = source_->defaultLess(a, b);
        const bool more = source_->defaultLess(b, a);
        if (!less && !more)
            return false;
        return descending ? more : less;
    };

    if (column == TrackColumn::Art)
        return tie();

    int order = 0;
    bool leftEmpty;
    bool rightEmpty;
    if (TrackModel::isNumeric(column)) {
        const qint64 x = source_->number(a, column);
        const qint64 y = source_->number(b, column);
        leftEmpty = x == 0;
        rightEmpty = y == 0;
        order = x < y ? -1 : (x > y ? 1 : 0);
    } else {
        // A track that cannot be read has its file name as title and nothing else to sort by.
        const auto value = [&](int row) {
            if (column != TrackColumn::Title &&
                source_->track(row).info.status != library::ReadStatus::Ok)
                return QString();
            return source_->text(row, column);
        };
        const QString x = value(a);
        const QString y = value(b);
        leftEmpty = x.isEmpty();
        rightEmpty = y.isEmpty();
        order = source_->compareText(x, y);
    }
    if (leftEmpty != rightEmpty)
        return descending ? leftEmpty : rightEmpty;
    if (order != 0)
        return order < 0;
    return tie();
}

} // namespace tacetos
