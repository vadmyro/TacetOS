// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "import/findpage.h"

#include "findplaylist.h"
#include "importconstants.h"
#include "journal.h"
#include "library/librarycontroller.h"
#include "libraryconstants.h"
#include "listreader.h"
#include "style/appfont.h"
#include "zipreader.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace tacetos {

using namespace import;

namespace {

constexpr int kRowHeight = 32;
constexpr int kNameMax = 100;

QString ltr(const char *text)
{
    return QCoreApplication::translate("find", text);
}

QString number(int value)
{
    return QLocale().toString(value);
}

QString minutes(qint64 ms)
{
    const qint64 seconds = (ms + 500) / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString fileOf(const QString &path)
{
    return QFileInfo(path).fileName();
}

bool inInbox(const QString &path)
{
    return path.startsWith(QStringLiteral("To Add/"));
}

} // namespace

FindPage::FindPage(LibraryController *controller, QWidget *parent)
    : QWidget(parent), controller_(controller)
{
    setObjectName(QStringLiteral("findPage"));
    store_ = new FindStore(controller->dataFolder(), this);
    job_ = new FindJob(this);
    if (controller->journal()) {
        connectToJournal(store_, controller->journal());
        connectToJournal(job_, controller->journal());
    }
    pick_ = [this] {
        return QFileDialog::getOpenFileNames(this, ltr("Add a list..."), QDir::homePath(),
                                             QStringLiteral("*.csv *.tsv *.txt"));
    };
    confirm_ = [this](const QString &text, const QString &button) {
        QMessageBox box(QMessageBox::Question, QString(), text, QMessageBox::NoButton, this);
        QPushButton *yes = box.addButton(button, QMessageBox::AcceptRole);
        box.addButton(ltr("Cancel"), QMessageBox::RejectRole);
        box.exec();
        return box.clickedButton() == yes;
    };
    askName_ = [this](const QString &current) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, ltr("Rename"), ltr("Rename"),
                                                   QLineEdit::Normal, current, &ok);
        return ok ? name : QString();
    };
    report_ = [this](const QString &text) { QMessageBox::information(this, QString(), text); };

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("findStack"));
    outer->addWidget(stack_);

    // The page with no list.
    empty_ = new QWidget(stack_);
    empty_->setObjectName(QStringLiteral("findEmpty"));
    auto *emptyLayout = new QVBoxLayout(empty_);
    emptyLayout->addStretch(1);
    auto *title = new QLabel(ltr("Find what you miss."), empty_);
    title->setObjectName(QStringLiteral("findEmptyTitle"));
    title->setFont(fontFor(TextStyle::Large));
    title->setAlignment(Qt::AlignHCenter);
    emptyLayout->addWidget(title);
    auto *hint = new QLabel(ltr("Drop a playlist exported with Exportify (CSV), or a text file "
                                "with one \"Artist - Title\" per line."),
                            empty_);
    hint->setObjectName(QStringLiteral("findEmptyHint"));
    hint->setFont(fontFor(TextStyle::Secondary));
    hint->setProperty("role", QStringLiteral("secondary"));
    hint->setAlignment(Qt::AlignHCenter);
    hint->setWordWrap(true);
    emptyLayout->addWidget(hint);
    emptyLayout->addSpacing(16);
    emptyAdd_ = new QPushButton(ltr("Add a list..."), empty_);
    emptyAdd_->setObjectName(QStringLiteral("findEmptyAdd"));
    emptyAdd_->setProperty("role", QStringLiteral("primary"));
    emptyAdd_->setFont(fontFor(TextStyle::Button));
    emptyLayout->addWidget(emptyAdd_, 0, Qt::AlignHCenter);
    emptyLayout->addStretch(1);
    stack_->addWidget(empty_);

    // The page of a list.
    auto *content = new QWidget(stack_);
    content->setObjectName(QStringLiteral("findContent"));
    auto *column = new QVBoxLayout(content);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(8);

    auto *top = new QHBoxLayout;
    combo_ = new QComboBox(content);
    combo_->setObjectName(QStringLiteral("findCombo"));
    combo_->setMinimumWidth(220);
    combo_->setFont(fontFor(TextStyle::Body));
    top->addWidget(combo_);
    counts_ = new QLabel(content);
    counts_->setObjectName(QStringLiteral("findCounts"));
    counts_->setFont(fontFor(TextStyle::Body));
    top->addWidget(counts_, 1);
    column->addLayout(top);

    message_ = new QLabel(ltr("This list cannot be read."), content);
    message_->setObjectName(QStringLiteral("findMessage"));
    message_->setProperty("role", QStringLiteral("danger"));
    message_->setFont(fontFor(TextStyle::Body));
    message_->hide();
    column->addWidget(message_);

    auto *buttons = new QHBoxLayout;
    auto makeButton = [&](const QString &text, const char *name) {
        auto *button = new QPushButton(text, content);
        button->setObjectName(QString::fromLatin1(name));
        button->setFont(fontFor(TextStyle::Button));
        button->setFocusPolicy(Qt::StrongFocus);
        return button;
    };
    playlist_ = makeButton(ltr("Make a playlist"), "findPlaylistButton");
    playlist_->setProperty("role", QStringLiteral("primary"));
    copy_ = makeButton(ltr("Copy the missing"), "findCopyButton");
    rename_ = makeButton(ltr("Rename"), "findRenameButton");
    delete_ = makeButton(ltr("Delete"), "findDeleteButton");
    buttons->addWidget(playlist_);
    buttons->addWidget(copy_);
    buttons->addStretch(1);
    buttons->addWidget(rename_);
    buttons->addWidget(delete_);
    column->addLayout(buttons);

    auto *filterRow = new QHBoxLayout;
    const char *filterNames[4] = {"findFilterAll", "findFilterToCheck", "findFilterMissing",
                                  "findFilterFound"};
    for (int i = 0; i < 4; ++i) {
        filters_[i] = makeButton(QString(), filterNames[i]);
        filters_[i]->setCheckable(true);
        filters_[i]->setAutoExclusive(true);
        filterRow->addWidget(filters_[i]);
        const FindFilter filter = FindFilter(i);
        connect(filters_[i], &QPushButton::clicked, this, [this, filter] {
            filterAuto_ = false;
            setFilter(filter);
        });
    }
    filterRow->addStretch(1);
    column->addLayout(filterRow);

    table_ = new QTableWidget(content);
    table_->setObjectName(QStringLiteral("findTable"));
    table_->setColumnCount(5);
    table_->setHorizontalHeaderLabels(
        {QStringLiteral("#"), ltr("Title"), ltr("Artist"), ltr("Album"), ltr("State")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(kRowHeight);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    table_->setShowGrid(false);
    column->addWidget(table_, 1);

    bar_ = new QProgressBar(content);
    bar_->setObjectName(QStringLiteral("findBar"));
    bar_->setRange(0, 1);
    bar_->setFormat(QStringLiteral("%v"));
    bar_->hide();
    column->addWidget(bar_);
    stack_->addWidget(content);

    connect(emptyAdd_, &QPushButton::clicked, this, &FindPage::addFromDialog);
    connect(combo_, &QComboBox::activated, this, &FindPage::onComboActivated);
    connect(playlist_, &QPushButton::clicked, this, &FindPage::makePlaylist);
    connect(copy_, &QPushButton::clicked, this, &FindPage::copyMissing);
    connect(rename_, &QPushButton::clicked, this, &FindPage::renameList);
    connect(delete_, &QPushButton::clicked, this, &FindPage::deleteList);
    connect(table_, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const int row = table_->rowAt(pos.y());
        if (row < 0)
            return;
        if (QMenu *menu = entryMenu(entryOfRow(row))) {
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->popup(table_->viewport()->mapToGlobal(pos));
        }
    });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const int entry = entryOfRow(row);
        const QList<FindResult> results = resultsOf(currentId_);
        if (entry >= 0 && entry < results.size() && results[entry].state == FindState::Found)
            emit showInLibraryRequested(results[entry].path);
    });
    connect(store_, &FindStore::changed, this, [this] {
        rebuildCombo();
        check();
    });
    connect(job_, &FindJob::findProgress, this, [this](int done, int total) {
        bar_->setRange(0, total);
        bar_->setValue(done);
        bar_->setFormat(ltr("Checking %1 of %2").arg(number(done), number(total)));
        bar_->setTextVisible(true);
        bar_->setAccessibleName(bar_->format());
        bar_->setVisible(true);
    });
    connect(job_, &FindJob::findFinished, this, &FindPage::onFinished);
    // The states are worked out again after every scan and sort.
    connect(controller_, &LibraryController::tracksChanged, this, &FindPage::check);
    connect(controller_, &LibraryController::stateChanged, this, &FindPage::check);

    store_->read();
    rebuildCombo();
    check();
}

FindPage::~FindPage() = default;

const FindList *FindPage::current() const
{
    return store_->list(currentId_);
}

QList<FindResult> FindPage::resultsOf(const QString &id) const
{
    return results_.value(id);
}

void FindPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    filterAuto_ = true;
    check();
}

void FindPage::rebuildCombo()
{
    const QList<FindList> lists = store_->lists();
    if (current() == nullptr)
        currentId_ = lists.isEmpty() ? QString() : lists.last().id;
    QSignalBlocker blocker(combo_);
    combo_->clear();
    int at = 0;
    for (int i = 0; i < lists.size(); ++i) {
        const QString name = lists[i].name.isEmpty() ? lists[i].id : lists[i].name;
        combo_->addItem(name, lists[i].id);
        if (lists[i].id == currentId_)
            at = i;
    }
    combo_->addItem(ltr("Add a list..."), QString());
    combo_->setCurrentIndex(lists.isEmpty() ? -1 : at);
    refreshView();
}

void FindPage::onComboActivated(int index)
{
    const QString id = combo_->itemData(index).toString();
    if (id.isEmpty()) {
        // "Add a list...": back to the list shown, then the dialog.
        const QList<FindList> lists = store_->lists();
        for (int i = 0; i < lists.size(); ++i) {
            if (lists[i].id == currentId_)
                combo_->setCurrentIndex(i);
        }
        addFromDialog();
        return;
    }
    showList(id);
}

void FindPage::showList(const QString &id)
{
    if (!store_->list(id))
        return;
    currentId_ = id;
    filterAuto_ = true;
    for (int i = 0; i < combo_->count(); ++i) {
        if (combo_->itemData(i).toString() == id) {
            QSignalBlocker blocker(combo_);
            combo_->setCurrentIndex(i);
        }
    }
    refreshView();
}

void FindPage::addFromDialog()
{
    const QStringList files = pick_();
    if (!files.isEmpty())
        addFiles(files);
}

bool FindPage::confirm(const QString &text, const QString &button)
{
    return confirm_(text, button);
}

void FindPage::report(const QString &text)
{
    report_(text);
}

void FindPage::addFiles(const QStringList &paths)
{
    QList<ParsedList> parsed;
    auto take = [&](const ListReadResult &result, const QString &name) {
        if (!result.ok()) {
            store_->logLine(journal::Level::Warning,
                            QStringLiteral("find list refused: ") + result.refusal);
            report(listRefusalText(result.refusal, name));
            return;
        }
        if (result.truncated)
            report(listTruncatedText(kListMaxEntries));
        for (const ParsedList &list : result.lists) {
            if (store_->hasSame(list) &&
                !confirm(ltr("This list is already in To find. Add it again?"), ltr("Add again")))
                continue;
            parsed << list;
        }
    };
    for (const QString &path : paths) {
        if (!path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) {
            take(readListFile(path), fileOf(path));
            continue;
        }
        archive::ZipReader zip(path);
        archive::ZipLimits limits;
        limits.entries = kAlbumZipMaxEntries;
        limits.unpackedBytes = kAlbumZipMaxBytes;
        if (!zip.open(limits)) {
            report(listRefusalText(QStringLiteral("unreadable"), fileOf(path)));
            continue;
        }
        for (const archive::ZipEntry &entry : zip.entries()) {
            const QString name = fileOf(entry.name);
            if (entry.folder || !name.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive) ||
                name.startsWith(QLatin1Char('.')) ||
                entry.name.startsWith(QLatin1String("__MACOSX/")))
                continue;
            if (entry.size > kListMaxBytes) {
                take(ListReadResult{{}, QStringLiteral("too-big"), false}, name);
                continue;
            }
            const QByteArray bytes = zip.read(entry);
            if (bytes.isEmpty() && entry.size > 0) {
                take(ListReadResult{{}, QStringLiteral("unreadable"), false}, name);
                continue;
            }
            take(readListBytes(bytes, name), name);
        }
    }
    if (parsed.isEmpty())
        return;
    const QStringList ids = store_->add(parsed);
    if (ids.isEmpty()) {
        report(store_->lastError());
        return;
    }
    currentId_ = ids.last();
    filterAuto_ = true;
    rebuildCombo();
}

void FindPage::check()
{
    if (controller_->state() != library::LibraryState::Ready) {
        results_.clear();
        refreshView();
        updateAttention();
        return;
    }
    FindRequest request;
    request.cacheFile = QDir(controller_->dataFolder()).filePath(library::kCacheFile);
    request.root = controller_->folder();
    for (const FindList &list : store_->lists()) {
        if (list.readable)
            request.lists << list;
    }
    if (request.lists.isEmpty()) {
        results_.clear();
        refreshView();
        updateAttention();
        return;
    }
    job_->start(request);
}

void FindPage::onFinished(const FindReport &report)
{
    bar_->hide();
    results_ = report.results;
    refreshView();
    updateAttention();
}

void FindPage::updateAttention()
{
    int count = 0;
    for (const QList<FindResult> &results : std::as_const(results_)) {
        for (const FindResult &result : results) {
            if (result.state != FindState::Found)
                ++count;
        }
    }
    if (count == attention_)
        return;
    attention_ = count;
    emit attentionChanged(count);
}

QString FindPage::entryText(const ListEntry &entry) const
{
    return entry.artists.isEmpty()
               ? entry.title
               : entry.artists.join(QStringLiteral(", ")) + QStringLiteral(" - ") + entry.title;
}

QString FindPage::stateText(const ListEntry &entry, const FindResult &result) const
{
    switch (result.state) {
    case FindState::Found:
        return inInbox(result.path) ? ltr("Found") + QLatin1Char(' ') + ltr("in To Add")
                                    : ltr("Found");
    case FindState::Missing:
        return ltr("Missing");
    case FindState::ToCheck:
        break;
    }
    switch (result.reason) {
    case FindReason::OtherDuration:
        return ltr("Another length: %1 instead of %2")
            .arg(minutes(result.trackDurationMs), minutes(entry.durationMs));
    case FindReason::OtherVersion:
        return ltr("Another version: %1").arg(result.trackTitle);
    case FindReason::NoArtist:
    case FindReason::None:
        break;
    }
    return ltr("Same title, no artist in the list");
}

void FindPage::setFilter(FindFilter filter)
{
    filter_ = filter;
    filterAuto_ = false;
    filters_[int(filter)]->setChecked(true);
    refreshView();
}

void FindPage::refreshView()
{
    const FindList *list = current();
    stack_->setCurrentIndex(list ? 1 : 0);
    if (!list)
        return;
    const bool readable = list->readable;
    message_->setVisible(!readable);
    for (QWidget *widget :
         {static_cast<QWidget *>(playlist_), static_cast<QWidget *>(copy_),
          static_cast<QWidget *>(rename_), static_cast<QWidget *>(table_),
          static_cast<QWidget *>(filters_[0]), static_cast<QWidget *>(filters_[1]),
          static_cast<QWidget *>(filters_[2]), static_cast<QWidget *>(filters_[3])})
        widget->setVisible(readable);
    counts_->setVisible(readable);
    if (!readable) {
        table_->setRowCount(0);
        return;
    }
    const bool haveResults = results_.contains(list->id);
    const QList<FindResult> results = resultsOf(list->id);
    int found = 0;
    int toCheck = 0;
    int missing = 0;
    for (const FindResult &result : results) {
        if (result.state == FindState::Found)
            ++found;
        else if (result.state == FindState::ToCheck)
            ++toCheck;
        else
            ++missing;
    }
    const int total = int(list->entries.size());
    if (haveResults) {
        counts_->setText(
            total == 1 ? ltr("1 track: %1 found, %2 to check, %3 missing")
                             .arg(number(found), number(toCheck), number(missing))
                       : ltr("%1 tracks: %2 found, %3 to check, %4 missing")
                             .arg(number(total), number(found), number(toCheck), number(missing)));
    } else {
        counts_->setText(total == 1 ? ltr("1 track") : ltr("%1 tracks").arg(number(total)));
    }
    if (filterAuto_ && haveResults) {
        filter_ = toCheck > 0   ? FindFilter::ToCheck
                  : missing > 0 ? FindFilter::Missing
                                : FindFilter::All;
    }
    filters_[0]->setText(ltr("All") + QStringLiteral(" %1").arg(number(total)));
    filters_[1]->setText(ltr("To check") + QStringLiteral(" %1").arg(number(toCheck)));
    filters_[2]->setText(ltr("Missing") + QStringLiteral(" %1").arg(number(missing)));
    filters_[3]->setText(ltr("Found") + QStringLiteral(" %1").arg(number(found)));
    filters_[int(filter_)]->setChecked(true);
    playlist_->setText(list->playlist.isEmpty() ? ltr("Make a playlist")
                                                : ltr("Update the playlist"));
    playlist_->setEnabled(found > 0);
    copy_->setEnabled(missing > 0);
    fillTable(*list, results);
}

void FindPage::fillTable(const FindList &list, const QList<FindResult> &results)
{
    table_->setUpdatesEnabled(false);
    table_->setRowCount(0);
    rowEntries_.clear();
    for (int i = 0; i < list.entries.size(); ++i) {
        if (i >= results.size())
            break;
        const FindResult &result = results[i];
        const bool shown = filter_ == FindFilter::All ||
                           (filter_ == FindFilter::ToCheck && result.state == FindState::ToCheck) ||
                           (filter_ == FindFilter::Missing && result.state == FindState::Missing) ||
                           (filter_ == FindFilter::Found && result.state == FindState::Found);
        if (shown)
            rowEntries_ << i;
    }
    table_->setRowCount(int(rowEntries_.size()));
    const QColor secondary = palette().color(QPalette::Disabled, QPalette::Text);
    for (int row = 0; row < rowEntries_.size(); ++row) {
        const int index = rowEntries_[row];
        const ListEntry &entry = list.entries[index];
        const FindResult &result = results[index];
        const QString text = stateText(entry, result);
        const QStringList cells = {number(index + 1), entry.title,
                                   entry.artists.join(QStringLiteral(", ")), entry.album};
        for (int column = 0; column < 4; ++column) {
            auto *item = new QTableWidgetItem(cells[column]);
            if (result.state == FindState::Missing)
                item->setForeground(secondary);
            table_->setItem(row, column, item);
        }
        if (result.state == FindState::ToCheck) {
            auto *cell = new QWidget(table_);
            auto *layout = new QHBoxLayout(cell);
            layout->setContentsMargins(4, 0, 4, 0);
            auto *reason = new QLabel(text, cell);
            reason->setAccessibleName(text);
            layout->addWidget(reason, 1);
            auto *thisOne = new QPushButton(ltr("It's this one"), cell);
            thisOne->setObjectName(QStringLiteral("findThisOne"));
            auto *notThisButton = new QPushButton(ltr("Not this one"), cell);
            notThisButton->setObjectName(QStringLiteral("findNotThis"));
            layout->addWidget(thisOne);
            layout->addWidget(notThisButton);
            connect(thisOne, &QPushButton::clicked, this, [this, index] { choose(index); });
            connect(notThisButton, &QPushButton::clicked, this, [this, index] { notThis(index); });
            table_->setCellWidget(row, 4, cell);
        } else {
            auto *item = new QTableWidgetItem(text);
            item->setData(Qt::AccessibleTextRole, text);
            if (result.state == FindState::Missing)
                item->setForeground(secondary);
            table_->setItem(row, 4, item);
        }
    }
    table_->setUpdatesEnabled(true);
}

int FindPage::entryOfRow(int row) const
{
    return row >= 0 && row < rowEntries_.size() ? rowEntries_[row] : -1;
}

QPushButton *FindPage::thisOneButton(int row) const
{
    QWidget *cell = table_->cellWidget(row, 4);
    return cell ? cell->findChild<QPushButton *>(QStringLiteral("findThisOne")) : nullptr;
}

QPushButton *FindPage::notThisButton(int row) const
{
    QWidget *cell = table_->cellWidget(row, 4);
    return cell ? cell->findChild<QPushButton *>(QStringLiteral("findNotThis")) : nullptr;
}

void FindPage::choose(int entry)
{
    const QList<FindResult> results = resultsOf(currentId_);
    if (entry < 0 || entry >= results.size() || results[entry].path.isEmpty())
        return;
    if (!store_->choose(currentId_, entry, results[entry].path))
        return;
    // The row changes at once; the check that follows confirms it.
    results_[currentId_][entry].state = FindState::Found;
    results_[currentId_][entry].reason = FindReason::None;
    refreshView();
    updateAttention();
    check();
}

void FindPage::notThis(int entry)
{
    const QList<FindResult> results = resultsOf(currentId_);
    if (entry < 0 || entry >= results.size() || results[entry].path.isEmpty())
        return;
    if (!store_->notThis(currentId_, entry, results[entry].path))
        return;
    results_[currentId_][entry] = FindResult();
    refreshView();
    updateAttention();
    check();
}

void FindPage::undoChoice(int entry)
{
    if (entry < 0 || !store_->undoChoice(currentId_, entry))
        return;
    check();
}

void FindPage::copyMissing()
{
    const FindList *list = current();
    if (!list)
        return;
    const QList<FindResult> results = resultsOf(list->id);
    QStringList lines;
    for (int i = 0; i < list->entries.size() && i < results.size(); ++i) {
        if (results[i].state == FindState::Missing)
            lines << entryText(list->entries[i]);
    }
    QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}

void FindPage::makePlaylist()
{
    const FindList *list = current();
    playlists::PlaylistStore *store = playlistStore_ ? playlistStore_() : nullptr;
    if (!list || !store)
        return;
    const QStringList tracks = foundPaths(resultsOf(list->id));
    if (tracks.isEmpty())
        return;
    FindPlaylist playlist(store, controller_->folder());
    if (controller_->journal())
        connectToJournal(&playlist, controller_->journal());
    FindPlaylistResult result;
    if (list->playlist.isEmpty()) {
        result = playlist.make(list->name, tracks);
    } else {
        result = playlist.update(list->name, list->playlist, list->playlistSha256, tracks);
        if (result.needsQuestion) {
            const QString name = QFileInfo(list->playlist).completeBaseName();
            if (!confirm(ltr("The playlist %1 was changed since it was made. Replace it with the "
                             "%2 tracks found?")
                             .arg(name, number(int(tracks.size()))),
                         ltr("Replace")))
                return;
            result =
                playlist.update(list->name, list->playlist, list->playlistSha256, tracks, true);
        }
    }
    if (!result.ok) {
        if (!result.error.isEmpty())
            report(result.error);
        return;
    }
    store_->setPlaylist(currentId_, result.path, result.sha256);
    emit playlistWritten();
}

void FindPage::renameList()
{
    const FindList *list = current();
    if (!list)
        return;
    const QString name = askName_(list->name).trimmed();
    if (name.isEmpty() || name.size() > kNameMax || name.contains(QLatin1Char('\n')))
        return;
    store_->rename(currentId_, name);
}

void FindPage::deleteList()
{
    const FindList *list = current();
    if (!list)
        return;
    const QString name = list->name.isEmpty() ? list->id : list->name;
    if (!confirm(ltr("Delete the list %1? Your music and the playlists stay.").arg(name),
                 ltr("Delete")))
        return;
    const QString id = currentId_;
    currentId_.clear();
    results_.remove(id);
    store_->remove(id);
    updateAttention();
}

QMenu *FindPage::entryMenu(int entry)
{
    const FindList *list = current();
    const QList<FindResult> results = resultsOf(currentId_);
    if (!list || entry < 0 || entry >= list->entries.size() || entry >= results.size())
        return nullptr;
    auto *menu = new QMenu(this);
    const QString text = entryText(list->entries[entry]);
    menu->addAction(ltr("Copy"), this, [text] { QApplication::clipboard()->setText(text); });
    const FindResult result = results[entry];
    if (result.state == FindState::Found) {
        const QString folder =
            QFileInfo(QDir(controller_->folder()).filePath(result.path)).absolutePath();
        menu->addAction(ltr("Show in the file manager"), this, [this, folder] {
            if (open_)
                open_(folder);
        });
        menu->addAction(ltr("Not this one"), this, [this, entry] { notThis(entry); });
    }
    if (!list->entries[entry].chosen.isEmpty())
        menu->addAction(ltr("Undo my choice"), this, [this, entry] { undoChoice(entry); });
    return menu;
}

} // namespace tacetos
