// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/librarypage.h"

#include "library/librarycontroller.h"
#include "library/thumbnails.h"
#include "library/trackmodel.h"
#include "style/appfont.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QTableView>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <journal.h>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

constexpr int ModeRole = Qt::UserRole;
constexpr int NameRole = Qt::UserRole + 1;
const QLatin1String kSettingsGroup("library/list");

int defaultWidth(TrackColumn column)
{
    switch (column) {
    case TrackColumn::Art:
        return 48;
    case TrackColumn::Number:
    case TrackColumn::Year:
    case TrackColumn::Time:
        return 72;
    case TrackColumn::Title:
        return 240;
    case TrackColumn::Path:
        return 320;
    default:
        return 160;
    }
}

QString groupText(int number)
{
    return QLocale().toString(number);
}

// The dash of a partly checked category.
QIcon partialIcon(const QColor &color)
{
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setPen(QPen(color, 2));
    painter.drawLine(4, 8, 12, 8);
    return QIcon(pixmap);
}

} // namespace

QString writeRefusalText(const WriteResult &result)
{
    switch (result.outcome) {
    case WriteOutcome::Ok:
        return QString();
    case WriteOutcome::FormatNotWritten:
        return ltr("TacetOS cannot write the tags of this format.");
    case WriteOutcome::InvalidValue:
        return ltr("%1 is not valid.").arg(result.field);
    default:
        return ltr("The file could not be written: %1.").arg(result.error);
    }
}

LibraryPage::LibraryPage(LibraryController *controller, QWidget *parent)
    : QWidget(parent), controller_(controller)
{
    setObjectName(QStringLiteral("libraryList"));
    model_ = new TrackModel(this);
    // Section 6: the thumbnails, emptied at start when the folder is too big.
    thumbs_ = new ThumbnailCache(controller_->dataFolder(), this);
    if (journal::Journal *journal = controller_->journal()) {
        connect(thumbs_, &ThumbnailCache::logLine, journal,
                [journal](journal::Level level, const QString &text) {
                    journal->add(level, journal::Domain::Library, QString(), text);
                });
    }
    thumbs_->trimAtStart();
    model_->setThumbnails(thumbs_, controller_->folder());
    proxy_ = new TrackFilterModel(this);
    proxy_->setTrackModel(model_);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The search and the three filters.
    auto *top = new QWidget(this);
    auto *topRow = new QHBoxLayout(top);
    topRow->setContentsMargins(16, 12, 16, 12);
    topRow->setSpacing(8);
    search_ = new QLineEdit(top);
    search_->setObjectName(QStringLiteral("trackSearch"));
    search_->setPlaceholderText(ltr("Search title, artist, album..."));
    search_->setAccessibleName(ltr("Search title, artist, album..."));
    search_->setClearButtonEnabled(false);
    search_->installEventFilter(this);
    topRow->addWidget(search_, 1);
    const auto makeCombo = [&](const char *name, const QString &accessible) {
        auto *combo = new QComboBox(top);
        combo->setObjectName(QString::fromLatin1(name));
        combo->setAccessibleName(accessible);
        combo->setMinimumWidth(140);
        topRow->addWidget(combo);
        return combo;
    };
    genre_ = makeCombo("genreFilter", ltr("Genre"));
    language_ = makeCombo("languageFilter", ltr("Language"));
    category_ = makeCombo("categoryFilter", ltr("Categories"));
    layout->addWidget(top);

    // The list, or the message when nothing matches.
    stack_ = new QStackedWidget(this);
    table_ = new QTableView(stack_);
    table_->setObjectName(QStringLiteral("trackTable"));
    table_->setAccessibleName(ltr("Library"));
    table_->setModel(proxy_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->setWordWrap(false);
    table_->setTextElideMode(Qt::ElideRight);
    table_->setFrameShape(QFrame::NoFrame);
    table_->setFont(fontFor(TextStyle::Body));
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(ROW_HEIGHT);
    table_->verticalHeader()->setMinimumSectionSize(ROW_HEIGHT);
    table_->horizontalHeader()->setHighlightSections(false);
    table_->horizontalHeader()->setSectionsMovable(false);
    table_->horizontalHeader()->setStretchLastSection(false);
    table_->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    table_->setSortingEnabled(true);
    table_->setDragEnabled(true);
    table_->setDragDropMode(QAbstractItemView::DragOnly);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    table_->installEventFilter(this);
    stack_->addWidget(table_);

    noMatch_ = new QWidget(stack_);
    noMatch_->setObjectName(QStringLiteral("noMatch"));
    auto *noMatchLayout = new QVBoxLayout(noMatch_);
    noMatchLayout->setAlignment(Qt::AlignCenter);
    auto *noMatchText = new QLabel(ltr("No track matches."), noMatch_);
    noMatchText->setObjectName(QStringLiteral("noMatchText"));
    noMatchText->setProperty("role", QStringLiteral("secondary"));
    noMatchText->setFont(fontFor(TextStyle::Secondary));
    noMatchText->setAlignment(Qt::AlignCenter);
    clearFilters_ = new QPushButton(ltr("Clear the filters"), noMatch_);
    clearFilters_->setObjectName(QStringLiteral("clearFilters"));
    clearFilters_->setProperty("role", QStringLiteral("link"));
    clearFilters_->setFont(fontFor(TextStyle::Secondary));
    clearFilters_->setCursor(Qt::PointingHandCursor);
    noMatchLayout->addWidget(noMatchText);
    noMatchLayout->addWidget(clearFilters_, 0, Qt::AlignCenter);
    stack_->addWidget(noMatch_);
    layout->addWidget(stack_, 1);

    // The footer.
    auto *footerBox = new QWidget(this);
    footerBox->setObjectName(QStringLiteral("footerBox"));
    footerBox->setFixedHeight(32);
    auto *footerRow = new QHBoxLayout(footerBox);
    footerRow->setContentsMargins(16, 0, 16, 0);
    footer_ = new QLabel(footerBox);
    footer_->setObjectName(QStringLiteral("trackFooter"));
    footer_->setProperty("role", QStringLiteral("secondary"));
    footer_->setFont(fontFor(TextStyle::Secondary));
    footerRow->addWidget(footer_);
    layout->addWidget(footerBox);

    searchTimer_ = new QTimer(this);
    searchTimer_->setSingleShot(true);
    searchTimer_->setInterval(SEARCH_DELAY_MS);
    connect(searchTimer_, &QTimer::timeout, this, &LibraryPage::applySearchNow);
    connect(search_, &QLineEdit::textChanged, searchTimer_, qOverload<>(&QTimer::start));
    for (QComboBox *combo : {genre_, language_, category_})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { applyFilters(); });
    connect(clearFilters_, &QPushButton::clicked, this, &LibraryPage::clearAll);

    connect(proxy_, &QAbstractItemModel::modelReset, this, &LibraryPage::updateFooter);
    connect(proxy_, &QAbstractItemModel::rowsInserted, this, &LibraryPage::updateFooter);
    connect(proxy_, &QAbstractItemModel::rowsRemoved, this, &LibraryPage::updateFooter);
    connect(proxy_, &QAbstractItemModel::layoutChanged, this, &LibraryPage::updateFooter);
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] { updateFooter(); });
    connect(table_, &QTableView::doubleClicked, this, [this] {
        const QStringList paths = selectedPaths();
        if (!paths.isEmpty())
            emit editRequested(paths);
    });
    connect(table_, &QTableView::customContextMenuRequested, this, &LibraryPage::showRowMenu);
    connect(table_->horizontalHeader(), &QHeaderView::customContextMenuRequested, this,
            &LibraryPage::showHeaderMenu);
    connect(table_->horizontalHeader(), &QHeaderView::sectionResized, this,
            [this] { saveColumns(); });
    connect(table_->horizontalHeader(), &QHeaderView::sortIndicatorChanged, this,
            [this] { saveColumns(); });
    // Section 6.2: the thumbnails of the rows that left the screen are no longer wanted.
    connect(table_->verticalScrollBar(), &QScrollBar::valueChanged, this,
            [this] { QTimer::singleShot(0, this, [this] { retainVisibleThumbnails(); }); });

    auto *find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, this, &LibraryPage::focusSearch);

    // Section 5.1: every end of a job that changes the cache reads the rows again.
    connect(controller_, &LibraryController::tracksChanged, this, [this] { reload(); });
    connect(controller_, &LibraryController::stateChanged, this, [this] { reload(); });

    restoreColumns();
    reload();
}

QString LibraryPage::currentPath() const
{
    const QModelIndex current = table_->currentIndex();
    return current.isValid() ? proxy_->pathAt(current.row()) : QString();
}

QStringList LibraryPage::selectedPaths() const
{
    QStringList paths;
    QList<int> rows;
    for (const QModelIndex &index : table_->selectionModel()->selectedRows())
        rows.append(index.row());
    std::sort(rows.begin(), rows.end());
    for (int row : rows)
        paths.append(proxy_->pathAt(row));
    return paths;
}

void LibraryPage::selectPaths(const QStringList &paths)
{
    QItemSelection selection;
    for (int row = 0; row < proxy_->rowCount(); ++row) {
        if (paths.contains(proxy_->pathAt(row))) {
            const QModelIndex first = proxy_->index(row, 0);
            const QModelIndex last = proxy_->index(row, proxy_->columnCount() - 1);
            selection.select(first, last);
        }
    }
    table_->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
}

void LibraryPage::reload()
{
    if (controller_->folder().isEmpty() || controller_->state() != LibraryState::Ready)
        return;
    const QStringList selected = selectedPaths();
    const QString current = currentPath();
    const int scroll = table_->verticalScrollBar()->value();

    const LibrarySettings::LoadResult loaded = LibrarySettings::load(controller_->folder());
    model_->setSettings(loaded.settings);
    model_->setThumbnails(thumbs_, controller_->folder());
    model_->setCacheFile(QDir(controller_->dataFolder()).filePath(kCacheFile));
    if (!model_->reload())
        return;
    buildFilters();

    if (!selected.isEmpty())
        selectPaths(selected);
    if (!current.isEmpty()) {
        for (int row = 0; row < proxy_->rowCount(); ++row) {
            if (proxy_->pathAt(row) == current) {
                table_->selectionModel()->setCurrentIndex(proxy_->index(row, 0),
                                                          QItemSelectionModel::NoUpdate);
                table_->verticalScrollBar()->setValue(scroll);
                break;
            }
        }
    }
    updateFooter();
}

void LibraryPage::retainVisibleThumbnails()
{
    const int rows = proxy_->rowCount();
    int first = table_->rowAt(0);
    int last = table_->rowAt(table_->viewport()->height() - 1);
    if (first < 0)
        first = 0;
    if (last < 0)
        last = rows - 1;
    QStringList paths;
    const QString prefix = controller_->folder() + QLatin1Char('/');
    for (int row = first; row <= last && row < rows; ++row)
        paths.append(prefix + proxy_->pathAt(row));
    thumbs_->retainOnly(paths);
}

// Section 5.5: the entries of the three filters. A filter on a name that is gone goes back
// to "All ...".
void LibraryPage::buildFilters()
{
    const LibrarySettings &settings = model_->settings();
    const auto fill = [](QComboBox *combo, const QString &all, const QStringList &names,
                         const QStringList &extra, const QString &none) {
        const int oldMode = combo->currentData(ModeRole).toInt();
        const QString oldName = combo->currentData(NameRole).toString();
        const QSignalBlocker blocker(combo);
        combo->clear();
        combo->addItem(all);
        combo->setItemData(0, int(TrackFilterModel::Mode::All), ModeRole);
        const auto add = [&](const QString &name, bool italic) {
            combo->addItem(name);
            const int index = combo->count() - 1;
            combo->setItemData(index, int(TrackFilterModel::Mode::Entry), ModeRole);
            combo->setItemData(index, name, NameRole);
            if (italic) {
                QFont font = combo->font();
                font.setItalic(true);
                combo->setItemData(index, font, Qt::FontRole);
            }
        };
        for (const QString &name : names)
            add(name, false);
        for (const QString &name : extra)
            add(name, true);
        combo->addItem(none);
        combo->setItemData(combo->count() - 1, int(TrackFilterModel::Mode::None), ModeRole);
        int found = 0;
        for (int i = 1; i < combo->count(); ++i) {
            if (combo->itemData(i, ModeRole).toInt() == oldMode &&
                combo->itemData(i, NameRole).toString() == oldName && oldMode != 0)
                found = i;
        }
        combo->setCurrentIndex(found);
    };
    fill(genre_, ltr("All genres"), settings.genres, {}, ltr("No genre"));
    fill(language_, ltr("All languages"), settings.languages, {}, ltr("No language"));
    fill(category_, ltr("All categories"), settings.categories, model_->foundCategories(),
         ltr("No category"));
    applyFilters();
}

void LibraryPage::applyFilters()
{
    const auto filter = [](const QComboBox *combo) {
        TrackFilterModel::Filter result;
        result.mode = TrackFilterModel::Mode(combo->currentData(ModeRole).toInt());
        result.name = combo->currentData(NameRole).toString();
        return result;
    };
    proxy_->setGenre(filter(genre_));
    proxy_->setLanguage(filter(language_));
    proxy_->setCategory(filter(category_));
    updateFooter();
}

void LibraryPage::applySearchNow()
{
    searchTimer_->stop();
    proxy_->setSearch(search_->text());
    updateFooter();
}

void LibraryPage::clearAll()
{
    search_->clear();
    searchTimer_->stop();
    for (QComboBox *combo : {genre_, language_, category_}) {
        const QSignalBlocker blocker(combo);
        combo->setCurrentIndex(0);
    }
    proxy_->clearFilters();
    updateFooter();
}

void LibraryPage::focusSearch()
{
    search_->setFocus();
    search_->selectAll();
}

// Section 5.6.
void LibraryPage::updateFooter()
{
    const int shown = proxy_->rowCount();
    const int selected = static_cast<int>(table_->selectionModel()->selectedRows().size());
    if (selected >= 2) {
        footer_->setText(
            ltr("%1 of %2 tracks selected").arg(groupText(selected), groupText(shown)));
    } else {
        QList<int> rows;
        rows.reserve(shown);
        for (int row = 0; row < shown; ++row)
            rows.append(proxy_->mapToSource(proxy_->index(row, 0)).row());
        const double gigabytes = double(model_->totalSize(rows)) / 1e9;
        footer_->setText(
            ltr("%1 tracks, %2 GB").arg(groupText(shown), QLocale().toString(gigabytes, 'f', 1)));
    }
    // Section 5.5: the message replaces the list when the search and the filters hide every row.
    stack_->setCurrentWidget(shown == 0 && model_->rowCount() > 0 ? noMatch_ : table_);
}

bool LibraryPage::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (watched == search_ && key->key() == Qt::Key_Escape) {
            search_->clear();
            applySearchNow();
            return true;
        }
        if (watched == table_ && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
            const QStringList paths = selectedPaths();
            if (!paths.isEmpty())
                emit editRequested(paths);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// Section 5.2: the columns and their widths, the column and the direction of the order.
void LibraryPage::saveColumns()
{
    if (restoring_)
        return;
    QSettings settings;
    settings.beginGroup(kSettingsGroup);
    QStringList shown;
    QVariantList widths;
    for (int i = 0; i < kTrackColumnCount; ++i) {
        if (!table_->isColumnHidden(i))
            shown.append(columnKey(static_cast<TrackColumn>(i)));
        widths.append(table_->columnWidth(i));
    }
    settings.setValue(QStringLiteral("shown"), shown);
    settings.setValue(QStringLiteral("widths"), widths);
    QHeaderView *header = table_->horizontalHeader();
    settings.setValue(QStringLiteral("sortColumn"), header->sortIndicatorSection());
    settings.setValue(QStringLiteral("sortOrder"), int(header->sortIndicatorOrder()));
}

void LibraryPage::restoreColumns()
{
    restoring_ = true;
    QSettings settings;
    settings.beginGroup(kSettingsGroup);
    const bool known = settings.contains(QStringLiteral("shown"));
    const QStringList shown = settings.value(QStringLiteral("shown")).toStringList();
    const QVariantList widths = settings.value(QStringLiteral("widths")).toList();
    for (int i = 0; i < kTrackColumnCount; ++i) {
        const auto column = static_cast<TrackColumn>(i);
        const bool show = column == TrackColumn::Title ||
                          (known ? shown.contains(columnKey(column)) : columnShownAtFirst(column));
        table_->setColumnHidden(i, !show);
        const int width = i < widths.size() && widths.at(i).toInt() > 0 ? widths.at(i).toInt()
                                                                        : defaultWidth(column);
        table_->setColumnWidth(i, width);
    }
    const int sortColumn = settings.value(QStringLiteral("sortColumn"), -1).toInt();
    const auto order = Qt::SortOrder(settings.value(QStringLiteral("sortOrder")).toInt());
    if (sortColumn >= 0 && sortColumn < kTrackColumnCount)
        table_->sortByColumn(sortColumn, order == Qt::DescendingOrder ? Qt::DescendingOrder
                                                                      : Qt::AscendingOrder);
    else
        table_->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    restoring_ = false;
}

bool LibraryPage::columnShown(int column) const
{
    return !table_->isColumnHidden(column);
}

void LibraryPage::setColumnShown(int column, bool shown)
{
    if (column < 0 || column >= kTrackColumnCount || column == int(TrackColumn::Title))
        return;
    table_->setColumnHidden(column, !shown);
    saveColumns();
}

QMenu *LibraryPage::makeHeaderMenu()
{
    delete menu_;
    menu_ = new QMenu(this);
    for (int i = 0; i < kTrackColumnCount; ++i) {
        const auto column = static_cast<TrackColumn>(i);
        const QString title = column == TrackColumn::Art ? ltr("Cover art") : columnTitle(column);
        QAction *action = menu_->addAction(title);
        action->setCheckable(true);
        action->setChecked(columnShown(i));
        action->setEnabled(column != TrackColumn::Title);
        action->setData(i);
        connect(action, &QAction::toggled, this, [this, i](bool on) { setColumnShown(i, on); });
    }
    return menu_;
}

void LibraryPage::showHeaderMenu(const QPoint &pos)
{
    QMenu *menu = makeHeaderMenu();
    menu->popup(table_->horizontalHeader()->mapToGlobal(pos));
}

QMenu *LibraryPage::makeRowMenu()
{
    return makeRowMenu(selectedPaths());
}

QMenu *LibraryPage::makeRowMenu(const QStringList &paths)
{
    if (paths.isEmpty())
        return nullptr;
    delete menu_;
    menu_ = new QMenu(this);
    QAction *edit = menu_->addAction(ltr("Edit tags..."));
    edit->setObjectName(QStringLiteral("editTags"));
    connect(edit, &QAction::triggered, this, [this, paths] { emit editRequested(paths); });

    QMenu *categories = menu_->addMenu(ltr("Categories"));
    categories->setObjectName(QStringLiteral("categoriesMenu"));
    const QStringList known = model_->settings().categories;
    // Every selected track, with its categories, to tell all, some and none.
    const QColor dash = palette().color(QPalette::Text);
    for (const QString &category : known) {
        int having = 0;
        for (const QString &path : paths) {
            const int row = model_->rowOfPath(path);
            if (row < 0)
                continue;
            for (const QString &own : model_->track(row).info.grouping) {
                if (own.compare(category, Qt::CaseInsensitive) == 0) {
                    ++having;
                    break;
                }
            }
        }
        const Qt::CheckState state = having == 0              ? Qt::Unchecked
                                     : having == paths.size() ? Qt::Checked
                                                              : Qt::PartiallyChecked;
        QAction *action = categories->addAction(category);
        action->setCheckable(true);
        action->setChecked(state == Qt::Checked);
        action->setProperty("checkState", int(state));
        if (state == Qt::PartiallyChecked)
            action->setIcon(partialIcon(dash));
        // A click adds the category to every track, unless every track has it.
        connect(action, &QAction::triggered, this, [this, paths, category, state] {
            setCategory(paths, category, state != Qt::Checked);
        });
    }
    categories->setEnabled(!known.isEmpty());

    QAction *show = menu_->addAction(ltr("Show in the file manager"));
    show->setObjectName(QStringLiteral("showInFileManager"));
    connect(show, &QAction::triggered, this, [this, paths] { showInFileManager(paths); });
    if (menuExtender_)
        menuExtender_(menu_, paths);
    return menu_;
}

void LibraryPage::showRowMenu(const QPoint &pos)
{
    const QModelIndex index = table_->indexAt(pos);
    // A right click on a row that is not selected selects it first.
    if (index.isValid() && !table_->selectionModel()->isRowSelected(index.row()))
        table_->selectRow(index.row());
    QMenu *menu = makeRowMenu();
    if (menu)
        menu->popup(table_->viewport()->mapToGlobal(pos));
}

void LibraryPage::showFirstInFileManager()
{
    showInFileManager(selectedPaths());
}

void LibraryPage::showInFileManager(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    const QString folder =
        QFileInfo(QDir(controller_->folder()).filePath(paths.first())).absolutePath();
    if (folderOpener_)
        folderOpener_(folder);
    else
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

// Section 7.4: one write of `grouping` per track, the old list with the category added at its
// end or removed. It never moves a track.
void LibraryPage::setCategoryOfSelection(const QString &category, bool on)
{
    setCategory(selectedPaths(), category, on);
}

void LibraryPage::setCategory(const QStringList &paths, const QString &category, bool on)
{
    LibraryWorker *worker = controller_->worker();
    if (!worker || paths.isEmpty() || !writeJobs_.isEmpty())
        return;
    writeResults_.clear();
    failures_.clear();
    writesDone_ = 0;
    writesTotal_ = 0;

    QObject::disconnect(writeConnections_[0]);
    QObject::disconnect(writeConnections_[1]);
    writeConnections_[0] = connect(worker, &LibraryWorker::tagsWritten, this,
                                   [this](const QString &absolutePath, const WriteResult &result) {
                                       writeResults_.insert(absolutePath, result);
                                   });
    writeConnections_[1] =
        connect(worker, &LibraryWorker::jobFinished, this, [this](quint64 id, bool ran) {
            const auto it = writeJobs_.find(id);
            if (it == writeJobs_.end())
                return;
            const QString path = it.value();
            writeJobs_.erase(it);
            ++writesDone_;
            const QString absolute = QDir(controller_->folder()).filePath(path);
            WriteResult result = writeResults_.take(absolute);
            if (!ran) {
                result.outcome = WriteOutcome::SaveFailed;
                result.error = ltr("The music folder is gone.");
            }
            if (!result.ok())
                failures_.append(QStringLiteral("%1: %2").arg(path, writeRefusalText(result)));
            if (writesTotal_ > 1)
                controller_->showJob(ltr("Writing tags"), writesDone_, writesTotal_);
            if (!writeJobs_.isEmpty())
                return;
            QObject::disconnect(writeConnections_[0]);
            QObject::disconnect(writeConnections_[1]);
            controller_->clearJob();
            if (!failures_.isEmpty()) {
                const QString text = ltr("%1 tracks could not be changed.").arg(failures_.size()) +
                                     QLatin1Char('\n') + failures_.join(QLatin1Char('\n'));
                if (failureReporter_)
                    failureReporter_(text);
                else
                    QMessageBox::warning(this, QString(), text);
            }
            emit categoriesWritten();
        });

    for (const QString &path : paths) {
        const int row = model_->rowOfPath(path);
        if (row < 0)
            continue;
        QStringList list = model_->track(row).info.grouping;
        bool has = false;
        for (const QString &own : list) {
            if (own.compare(category, Qt::CaseInsensitive) == 0)
                has = true;
        }
        if (on == has)
            continue;
        if (on) {
            list.append(category);
        } else {
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [&](const QString &own) {
                                          return own.compare(category, Qt::CaseInsensitive) == 0;
                                      }),
                       list.end());
        }
        TagChanges changes;
        changes.grouping = list;
        ++writesTotal_;
        const quint64 id =
            worker->requestTagWrite(QDir(controller_->folder()).filePath(path), changes);
        writeJobs_.insert(id, path);
    }
    if (writesTotal_ == 0) {
        QObject::disconnect(writeConnections_[0]);
        QObject::disconnect(writeConnections_[1]);
        return;
    }
    if (writesTotal_ > 1)
        controller_->showJob(ltr("Writing tags"), 0, writesTotal_);
}

} // namespace tacetos
