// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "playlists/playlistpage.h"

#include "library/trackmodel.h"
#include "playlists/playlistsection.h"
#include "style/appfont.h"

#include <QDateTime>
#include <QDir>
#include <QDropEvent>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QRandomGenerator>
#include <QShortcut>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <playlistconstants.h>
#include <smart.h>

namespace tacetos {

namespace pl = playlists;

namespace {

constexpr int kTrackRole = Qt::UserRole;
constexpr QLatin1String kRowsMimeType{"application/x-tacetos-playlist-rows"};

class Table : public QTableWidget
{
public:
    explicit Table(PlaylistPage *page) : QTableWidget(0, 6, page), page_(page) {}

protected:
    QStringList mimeTypes() const override { return {kRowsMimeType, pl::kTrackMimeType}; }
    QMimeData *mimeData(const QList<QTableWidgetItem *> &) const override
    {
        auto *data = new QMimeData;
        data->setData(kRowsMimeType, "rows");
        return data;
    }
    void dragMoveEvent(QDragMoveEvent *event) override
    {
        QTableWidget::dragMoveEvent(event); // the scroll near the edges
        if (accepts(event))
            event->acceptProposedAction();
        else
            event->ignore();
    }
    void dropEvent(QDropEvent *event) override
    {
        setState(NoState);
        if (!accepts(event)) {
            event->ignore();
            return;
        }
        const QPoint pos = event->position().toPoint();
        int row = rowAt(pos.y());
        if (row < 0)
            row = rowCount();
        else if (pos.y() > rowViewportPosition(row) + rowHeight(row) / 2)
            ++row;
        const QMimeData *data = event->mimeData();
        const QByteArray tracks = data->data(pl::kTrackMimeType);
        // The page writes the file and fills the table: Qt must not remove any row.
        event->setDropAction(Qt::CopyAction);
        event->accept();
        if (data->hasFormat(kRowsMimeType))
            page_->moveRows(row);
        else
            page_->insertTracks(
                row, QString::fromUtf8(tracks).split(QLatin1Char('\n'), Qt::SkipEmptyParts));
    }

private:
    bool accepts(const QDropEvent *event) const
    {
        if (!page_->editable())
            return false;
        if (event->mimeData()->hasFormat(pl::kTrackMimeType))
            return true;
        return event->source() == this && event->mimeData()->hasFormat(kRowsMimeType);
    }

    PlaylistPage *page_;
};

QString minutes(qint64 ms)
{
    const qint64 seconds = ms / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString totalTime(qint64 ms)
{
    const qint64 whole = ms / 60000;
    if (whole < 60)
        return PlaylistPage::tr("%1 min").arg(whole);
    return PlaylistPage::tr("%1 h %2 min").arg(whole / 60).arg(whole % 60);
}

QString ruleText(const pl::SmartRule &rule)
{
    const QString fields[] = {PlaylistPage::tr("Genre"),    PlaylistPage::tr("Language"),
                              PlaylistPage::tr("Category"), PlaylistPage::tr("Artist"),
                              PlaylistPage::tr("Year"),     PlaylistPage::tr("Added"),
                              PlaylistPage::tr("Folder")};
    const QString operators[] = {
        PlaylistPage::tr("is"),          PlaylistPage::tr("is not"),
        PlaylistPage::tr("has"),         PlaylistPage::tr("has not"),
        PlaylistPage::tr("contains"),    PlaylistPage::tr("before"),
        PlaylistPage::tr("after"),       PlaylistPage::tr("between"),
        PlaylistPage::tr("in the last"), PlaylistPage::tr("not in the last"),
        PlaylistPage::tr("in")};
    const QString head = fields[int(rule.field)] + QLatin1Char(' ') + operators[int(rule.op)];
    switch (rule.op) {
    case pl::SmartOp::InLastDays:
    case pl::SmartOp::NotInLastDays:
        return PlaylistPage::tr("%1 %2 days").arg(head).arg(rule.number);
    case pl::SmartOp::Between:
        return PlaylistPage::tr("%1 %2 and %3").arg(head).arg(rule.number).arg(rule.numberTo);
    case pl::SmartOp::Before:
    case pl::SmartOp::After:
        return head + QLatin1Char(' ') + QString::number(rule.number);
    default:
        break;
    }
    if (rule.field == pl::SmartField::Year)
        return head + QLatin1Char(' ') + QString::number(rule.number);
    return head + QLatin1Char(' ') + rule.text;
}

QString rulesText(const pl::SmartDefinition &definition)
{
    QStringList parts;
    for (const pl::SmartRule &rule : definition.rules) {
        QString part = ruleText(rule);
        // One sentence: "Genre is Rap, added in the last 30 days".
        if (!parts.isEmpty())
            part[0] = part.at(0).toLower();
        parts << part;
    }
    QString text = parts.join(definition.match == pl::SmartMatch::All ? QStringLiteral(", ")
                                                                      : PlaylistPage::tr(" or "));
    if (definition.limit > 0) {
        const QString orders[] = {
            PlaylistPage::tr("in library order"), PlaylistPage::tr("by path"),
            PlaylistPage::tr("by title"),         PlaylistPage::tr("newest"),
            PlaylistPage::tr("oldest"),           PlaylistPage::tr("latest years"),
            PlaylistPage::tr("earliest years"),   PlaylistPage::tr("at random")};
        text += QStringLiteral(", %1 %2").arg(definition.limit).arg(orders[int(definition.order)]);
    }
    return text;
}

} // namespace

PlaylistPage::PlaylistPage(PlaylistSection *section, QWidget *parent)
    : QWidget(parent), section_(section)
{
    setObjectName(QStringLiteral("playlistPage"));
    auto *layout = new QVBoxLayout(this);

    auto *head = new QHBoxLayout;
    name_ = new QLabel(this);
    name_->setProperty("role", QStringLiteral("title"));
    name_->setTextFormat(Qt::PlainText);
    name_->setFont(fontFor(TextStyle::Title));
    head->addWidget(name_, 1);
    edit_ = new QPushButton(tr("Edit rules..."), this);
    head->addWidget(edit_);
    shuffle_ = new QPushButton(tr("Shuffle again"), this);
    head->addWidget(shuffle_);
    layout->addLayout(head);
    auto *line = new QHBoxLayout;
    count_ = new QLabel(this);
    line->addWidget(count_);
    rules_ = new QLabel(this);
    rules_->setProperty("role", QStringLiteral("secondary"));
    rules_->setTextFormat(Qt::PlainText);
    rules_->setWordWrap(true);
    rules_->setFont(fontFor(TextStyle::Secondary));
    line->addWidget(rules_, 1);
    layout->addLayout(line);

    table_ = new Table(this);
    table_->setObjectName(QStringLiteral("playlistTable"));
    table_->setFont(fontFor(TextStyle::Body));
    table_->setHorizontalHeaderLabels(
        {tr("#"), QString(), tr("Title"), tr("Artist"), tr("Album"), tr("Time")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(40);
    table_->horizontalHeader()->setHighlightSections(false);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table_->setColumnWidth(0, 48);
    table_->setColumnWidth(1, 40);
    table_->setShowGrid(false);
    table_->setWordWrap(false);
    table_->setFrameShape(QFrame::NoFrame);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    table_->setDropIndicatorShown(true);
    layout->addWidget(table_, 1);

    footer_ = new QWidget(this);
    auto *foot = new QHBoxLayout(footer_);
    foot->setContentsMargins(0, 0, 0, 0);
    missing_ = new QLabel(footer_);
    foot->addWidget(missing_, 1);
    removeMissing_ = new QPushButton(tr("Remove missing"), footer_);
    foot->addWidget(removeMissing_);
    layout->addWidget(footer_);

    watcher_ = new QFileSystemWatcher(this);
    connect(watcher_, &QFileSystemWatcher::fileChanged, this, &PlaylistPage::reload);
    connect(section_, &PlaylistSection::refreshed, this, &PlaylistPage::reload);
    connect(edit_, &QPushButton::clicked, this, [this] { section_->editRules(path_); });
    connect(shuffle_, &QPushButton::clicked, this, &PlaylistPage::shuffle);
    connect(removeMissing_, &QPushButton::clicked, this, [this] {
        qsizetype count = 0;
        for (const pl::LibraryEntry &entry : std::as_const(loaded_.entries))
            count += entry.track.isEmpty() ? 1 : 0;
        const QString text = count == 1
                                 ? tr("Remove 1 missing track from this playlist?")
                                 : tr("Remove %1 missing tracks from this playlist?").arg(count);
        if (section_->confirm(text, tr("Remove")))
            apply(section_->store()->removeMissing(loaded_));
    });
    const auto shortcut = [this](const QKeySequence &keys, auto slot) {
        auto *made = new QShortcut(keys, table_, nullptr, nullptr, Qt::WidgetShortcut);
        connect(made, &QShortcut::activated, this, slot);
    };
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Up), [this] { moveSelection(-1); });
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Down), [this] { moveSelection(1); });
    shortcut(QKeySequence(Qt::Key_Delete), [this] { removeSelection(); });
    connect(table_, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QStringList tracks = selectedTracks();
        if (!tracks.isEmpty())
            emit trackMenuRequested(tracks, table_->viewport()->mapToGlobal(pos));
    });
}

void PlaylistPage::showPlaylist(const QString &path)
{
    path_ = path;
    table_->clearSelection();
    reload();
}

void PlaylistPage::addRow(const QString &track, const QString &text)
{
    const int row = table_->rowCount();
    table_->insertRow(row);
    const library::CachedTrack *found = track.isEmpty() ? nullptr : section_->track(track);
    QStringList cells{QString::number(row + 1),  QString(), text,
                      tr("Not in your library"), QString(), QString()};
    if (found) {
        const QString title = found->info.title;
        cells[2] = title.isEmpty() ? track.section(QLatin1Char('/'), -1) : title;
        cells[3] = found->info.artist;
        cells[4] = found->info.album;
        cells[5] = minutes(found->info.durationMs);
    }
    for (int column = 0; column < cells.size(); ++column) {
        auto *item = new QTableWidgetItem(cells.at(column));
        item->setData(kTrackRole, found ? track : QString());
        if (!found)
            item->setForeground(palette().color(QPalette::PlaceholderText));
        table_->setItem(row, column, item);
    }
    const TrackModel *model = section_->model();
    const int source = found ? model->rowOfPath(track) : -1;
    for (int column = 0; source >= 0 && column < model->columnCount(); ++column) {
        const QVariant art = model->data(model->index(source, column), Qt::DecorationRole);
        if (art.isValid()) {
            table_->item(row, 1)->setData(Qt::DecorationRole, art);
            break;
        }
    }
}

void PlaylistPage::reload()
{
    if (path_.isEmpty() || !section_->store())
        return;
    const QList<qsizetype> kept = selectedRows();
    table_->setRowCount(0);
    loaded_ = {};
    editable_ = false;

    const bool smart = path_.endsWith(pl::kSmartExtension);
    const QString file = QDir(section_->root()).filePath(path_);
    name_->setText(path_.section(QLatin1Char('/'), -1).section(QLatin1Char('.'), 0, -2));
    if (!watcher_->files().isEmpty())
        watcher_->removePaths(watcher_->files());
    watcher_->addPath(file);

    QString rules;
    bool random = false;
    if (smart) {
        const auto parsed = pl::loadSmart(file);
        if (parsed.ok()) {
            rules = rulesText(parsed.definition);
            random = parsed.definition.order == pl::SmartOrder::Random;
            const auto tracks =
                pl::evaluate(parsed.definition, section_->tracks(), section_->model()->settings(),
                             QDateTime::currentMSecsSinceEpoch());
            for (const library::CachedTrack &track : tracks)
                addRow(track.path, {});
        } else {
            rules = tr("This smart playlist cannot be read: %1").arg(parsed.problem);
        }
    } else if (section_->store()->load(path_, section_->index(), &loaded_)) {
        editable_ = true;
        for (const pl::LibraryEntry &entry : std::as_const(loaded_.entries))
            addRow(entry.track, entry.text);
    }

    qsizetype found = 0;
    qint64 time = 0;
    for (int row = 0; row < table_->rowCount(); ++row) {
        const QString track = table_->item(row, 0)->data(kTrackRole).toString();
        if (const library::CachedTrack *cached = section_->track(track)) {
            ++found;
            time += cached->info.durationMs;
        }
    }
    count_->setText(tr("%1, %2").arg(trackCountText(found), totalTime(time)));
    rules_->setText(rules);
    edit_->setVisible(smart);
    shuffle_->setVisible(random);
    const qsizetype missing = table_->rowCount() - found;
    missing_->setText(missing == 1 ? tr("1 missing") : tr("%1 missing").arg(missing));
    footer_->setVisible(editable_ && missing > 0);
    table_->setDragEnabled(editable_);
    table_->setAcceptDrops(editable_);
    for (const qsizetype row : kept) {
        for (int column = 0; row < table_->rowCount() && column < table_->columnCount(); ++column)
            table_->item(int(row), column)->setSelected(true);
    }
}

QList<qsizetype> PlaylistPage::selectedRows() const
{
    QList<qsizetype> rows;
    for (const QModelIndex &index : table_->selectionModel()->selectedRows())
        rows << index.row();
    std::sort(rows.begin(), rows.end());
    return rows;
}

QStringList PlaylistPage::selectedTracks() const
{
    QStringList tracks;
    for (const qsizetype row : selectedRows()) {
        const QString track = table_->item(int(row), 0)->data(kTrackRole).toString();
        if (!track.isEmpty())
            tracks << track;
    }
    return tracks;
}

void PlaylistPage::selectRows(qsizetype first, qsizetype count)
{
    table_->clearSelection();
    for (qsizetype row = first; row < first + count && row < table_->rowCount(); ++row) {
        for (int column = 0; column < table_->columnCount(); ++column)
            table_->item(int(row), column)->setSelected(true);
    }
}

void PlaylistPage::apply(const pl::StoreResult &result)
{
    if (result.ok)
        path_ = result.path; // a `.m3u` becomes a `.m3u8`
    else
        section_->report(PlaylistSection::errorText(result.error));
    reload();
}

void PlaylistPage::insertTracks(int row, const QStringList &tracks)
{
    if (editable_ && !tracks.isEmpty())
        apply(section_->store()->addTracks(loaded_, row, tracks));
}

void PlaylistPage::moveRows(int row)
{
    const QList<qsizetype> rows = selectedRows();
    if (!editable_ || rows.isEmpty())
        return;
    const qsizetype before =
        std::count_if(rows.begin(), rows.end(), [row](qsizetype r) { return r < row; });
    apply(section_->store()->moveEntries(loaded_, rows, row));
    selectRows(row - before, rows.size());
}

void PlaylistPage::moveSelection(int step)
{
    const QList<qsizetype> rows = selectedRows();
    if (rows.isEmpty())
        return;
    const qsizetype target = step < 0 ? rows.first() - 1 : rows.last() + 2;
    if (target >= 0 && target <= table_->rowCount())
        moveRows(int(target));
}

void PlaylistPage::removeSelection()
{
    const QList<qsizetype> rows = selectedRows();
    if (!editable_ || rows.isEmpty())
        return;
    table_->clearSelection();
    apply(section_->store()->removeEntries(loaded_, rows));
}

void PlaylistPage::shuffle()
{
    const QString file = QDir(section_->root()).filePath(path_);
    auto parsed = pl::loadSmart(file);
    if (!parsed.ok())
        return;
    parsed.definition.seed = QRandomGenerator::global()->bounded(1, 1000000000);
    if (!pl::saveSmart(file, parsed.definition))
        section_->report(tr("The playlist could not be saved: %1").arg(name_->text()));
    reload();
}

} // namespace tacetos
