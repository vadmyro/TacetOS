// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/tosortpage.h"

#include "library/librarycontroller.h"
#include "rules.h"
#include "style/appfont.h"
#include "walk.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QShowEvent>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

QString filesText(int count)
{
    return count == 1 ? ltr("1 file") : ltr("%1 files").arg(count);
}

} // namespace

ToSortPage::ToSortPage(LibraryController *controller, QWidget *parent)
    : QWidget(parent), controller_(controller)
{
    trasher_ = [](const QString &path, QString *error) {
        QFile file(path);
        if (file.moveToTrash())
            return true;
        if (error)
            *error = file.errorString();
        return false;
    };
    folderOpener_ = [](const QString &folder) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    };

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 16, 20, 16);
    outer->setSpacing(10);

    top_ = new QWidget(this);
    auto *topLayout = new QVBoxLayout(top_);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(4);
    auto *topRow = new QHBoxLayout();
    auto *texts = new QVBoxLayout();
    holds_ = new QLabel(top_);
    holds_->setObjectName(QStringLiteral("toSortHolds"));
    holds_->setFont(fontFor(TextStyle::Body));
    canSort_ = new QLabel(top_);
    canSort_->setObjectName(QStringLiteral("toSortCanSort"));
    canSort_->setFont(fontFor(TextStyle::Body));
    texts->addWidget(holds_);
    texts->addWidget(canSort_);
    topRow->addLayout(texts, 1);
    sortAll_ = new QPushButton(ltr("Sort the inbox"), top_);
    sortAll_->setObjectName(QStringLiteral("toSortAll"));
    sortAll_->setProperty("role", QStringLiteral("primary"));
    sortAll_->setFont(fontFor(TextStyle::Button));
    importMusic_ = new QPushButton(QCoreApplication::translate("import", "Import music..."), top_);
    importMusic_->setObjectName(QStringLiteral("toSortImport"));
    importMusic_->setProperty("role", QStringLiteral("secondary"));
    importMusic_->setFont(fontFor(TextStyle::Button));
    auto *importMenu = new QMenu(importMusic_);
    chooseFiles_ = importMenu->addAction(QCoreApplication::translate("import", "Choose files..."));
    chooseFolder_ =
        importMenu->addAction(QCoreApplication::translate("import", "Choose a folder..."));
    importMusic_->setMenu(importMenu);
    connect(chooseFiles_, &QAction::triggered, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, QCoreApplication::translate("import", "Choose files..."), QString(),
            QCoreApplication::translate(
                "import",
                "Music, archives and lists (*.mp3 *.flac *.ogg *.opus *.m4a *.aac *.wav *.aiff "
                "*.aif *.wma *.ape *.alac *.mpc *.wv *.zip *.csv *.tsv *.txt *.m3u *.m3u8)"));
        if (!files.isEmpty())
            controller_->startImport(files, import::ImportOrigin::Dialog);
    });
    connect(chooseFolder_, &QAction::triggered, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(
            this, QCoreApplication::translate("import", "Choose a folder..."));
        if (!folder.isEmpty())
            controller_->startImport({folder}, import::ImportOrigin::Dialog);
    });
    topRow->addWidget(importMusic_, 0, Qt::AlignTop);
    topRow->addWidget(sortAll_, 0, Qt::AlignTop);
    topLayout->addLayout(topRow);
    summary_ = new QLabel(top_);
    summary_->setObjectName(QStringLiteral("toSortSummary"));
    summary_->setFont(fontFor(TextStyle::Body));
    summary_->setWordWrap(true);
    summary_->hide();
    topLayout->addWidget(summary_);
    failed_ = new QLabel(top_);
    failed_->setObjectName(QStringLiteral("toSortFailed"));
    failed_->setFont(fontFor(TextStyle::Body));
    failed_->setProperty("role", QStringLiteral("danger"));
    failed_->setWordWrap(true);
    failed_->hide();
    topLayout->addWidget(failed_);
    outer->addWidget(top_);

    reading_ = new QLabel(ltr("Reading the inbox..."), this);
    reading_->setObjectName(QStringLiteral("toSortReading"));
    reading_->setProperty("role", QStringLiteral("secondary"));
    reading_->setFont(fontFor(TextStyle::Secondary));
    outer->addWidget(reading_);

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName(QStringLiteral("toSortScroll"));
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll_, 1);

    empty_ = new QWidget(this);
    auto *emptyLayout = new QVBoxLayout(empty_);
    emptyLayout->setAlignment(Qt::AlignCenter);
    emptyTitle_ = new QLabel(ltr("Nothing to sort."), empty_);
    emptyTitle_->setObjectName(QStringLiteral("toSortEmptyTitle"));
    emptyTitle_->setFont(fontFor(TextStyle::Large));
    emptyTitle_->setAlignment(Qt::AlignCenter);
    emptyText_ = new QLabel(ltr("Put music in the To Add folder of your library, then come back "
                                "here."),
                            empty_);
    emptyText_->setObjectName(QStringLiteral("toSortEmptyText"));
    emptyText_->setProperty("role", QStringLiteral("secondary"));
    emptyText_->setFont(fontFor(TextStyle::Secondary));
    emptyText_->setAlignment(Qt::AlignCenter);
    emptyText_->setWordWrap(true);
    showInbox_ = new QPushButton(ltr("Show To Add"), empty_);
    showInbox_->setObjectName(QStringLiteral("toSortShowInbox"));
    showInbox_->setProperty("role", QStringLiteral("secondary"));
    showInbox_->setFont(fontFor(TextStyle::Button));
    emptyLayout->addWidget(emptyTitle_);
    emptyLayout->addWidget(emptyText_);
    emptyLayout->addWidget(showInbox_, 0, Qt::AlignCenter);
    emptyDrop_ =
        new QLabel(QCoreApplication::translate("import", "Or drop music on this window."), empty_);
    emptyDrop_->setObjectName(QStringLiteral("toSortEmptyDrop"));
    emptyDrop_->setProperty("role", QStringLiteral("secondary"));
    emptyDrop_->setFont(fontFor(TextStyle::Secondary));
    emptyDrop_->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(emptyDrop_);
    empty_->hide();
    outer->addWidget(empty_, 1);

    top_->hide();
    scroll_->hide();

    connect(sortAll_, &QPushButton::clicked, this, &ToSortPage::sortInbox);
    connect(showInbox_, &QPushButton::clicked, this, &ToSortPage::showInbox);
    connect(controller_, &LibraryController::stateChanged, this, [this] {
        bindWorker();
        reload();
    });
    bindWorker();
    reload();
}

void ToSortPage::bindWorker()
{
    LibraryWorker *worker = controller_->worker();
    if (worker == boundWorker_.data())
        return;
    for (const QMetaObject::Connection &connection : std::as_const(connections_))
        disconnect(connection);
    connections_.clear();
    boundWorker_ = worker;
    planAsked_ = false;
    planAgain_ = false;
    if (!worker)
        return;
    connections_ << connect(worker, &LibraryWorker::planReady, this, &ToSortPage::onPlanReady);
    connections_ << connect(worker, &LibraryWorker::sortFinished, this,
                            &ToSortPage::onSortFinished);
    connections_ << connect(worker, &LibraryWorker::scanFinished, this, [this] { reload(); });
    connections_ << connect(worker, &LibraryWorker::rulesChangeFinished, this,
                            [this] { reload(); });
    connections_ << connect(worker, &LibraryWorker::tagsWritten, this, [this] { reload(); });
    connections_ << connect(worker, &LibraryWorker::jobFinished, this,
                            [this](quint64 id, bool ran) {
                                if (ran || !sorting_)
                                    return;
                                if (id == tableJobId_ || id == sortJobId_) {
                                    sorting_ = false;
                                    tableJobRuns_ = false;
                                    controller_->clearJob();
                                    updateButtons();
                                }
                            });
}

void ToSortPage::reload()
{
    LibraryWorker *worker = controller_->worker();
    if (!worker || controller_->state() != LibraryState::Ready)
        return;
    if (planAsked_) {
        planAgain_ = true;
        return;
    }
    planAsked_ = true;
    worker->requestPlan();
}

void ToSortPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reload();
}

void ToSortPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (!sorting_) {
        summary_->hide();
        failed_->hide();
    }
}

void ToSortPage::setRole(QLabel *label, const char *role)
{
    label->setProperty("role", QString::fromLatin1(role));
    label->style()->unpolish(label);
    label->style()->polish(label);
}

void ToSortPage::onPlanReady(const SortPlan &plan)
{
    planAsked_ = false;
    plan_ = plan;
    const QString root = controller_->folder();
    settings_ = LibrarySettings::load(root).settings;
    artistsStamp_ = stampOf(root, QStringLiteral("Artists.tsv"));
    QByteArray bytes;
    QFile file(QDir(root).filePath(QStringLiteral("Artists.tsv")));
    if (file.open(QIODevice::ReadOnly))
        bytes = file.readAll();
    artists_ = ArtistFile::fromBytes(bytes);
    table_ = ArtistTable::parse(bytes);
    tracks_.clear();
    inboxFiles_ = 0;
    LibraryCache cache;
    if (cache.openReader(QDir(controller_->dataFolder()).filePath(kCacheFile))) {
        for (const CachedTrack &track : cache.tracks(QStringLiteral("inbox"))) {
            tracks_.insert(track.path, track);
            ++inboxFiles_;
        }
    }
    planned_ = true;
    build();
    emit planShown();
    if (planAgain_) {
        planAgain_ = false;
        reload();
    }
}

void ToSortPage::clearContent()
{
    // What the user typed in a line is kept for the next plan.
    for (const NameLine &line : std::as_const(lines_)) {
        if (line.name && line.genre && line.language)
            typed_.insert(line.key, {line.name->text(), line.genre->currentText(),
                                     line.language->currentText()});
    }
    scroll_->takeWidget();
    delete content_;
    content_ = nullptr;
    lines_.clear();
    sectionTitles_.clear();
    noArtist_.clear();
    editButtons_.clear();
    duplicates_.clear();
    unreadable_.clear();
    showButtons_.clear();
}

void ToSortPage::build()
{
    clearContent();
    reading_->hide();
    const bool nothing = inboxFiles_ == 0;
    empty_->setVisible(nothing);
    top_->setVisible(!nothing);
    scroll_->setVisible(!nothing);
    if (nothing)
        return;

    holds_->setText(ltr("To Add holds %1.").arg(filesText(inboxFiles_)));
    canSort_->setText(ltr("%1 can be sorted now.").arg(plan_.moves.size()));

    content_ = new QWidget();
    content_->setObjectName(QStringLiteral("toSortContent"));
    auto *layout = new QVBoxLayout(content_);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    const auto heading = [&](const QString &title) {
        auto *label = new QLabel(title, content_);
        label->setFont(fontFor(TextStyle::Title));
        label->setObjectName(QStringLiteral("toSortHeading"));
        layout->addSpacing(8);
        layout->addWidget(label);
        sectionTitles_.append(title);
    };

    // The files that cannot be read, apart from the others.
    QStringList paths = tracks_.keys();
    std::sort(paths.begin(), paths.end());
    QSet<QString> unreadable;
    for (const QString &path : std::as_const(paths)) {
        if (tracks_.value(path).info.status != ReadStatus::Ok) {
            unreadable.insert(path);
            unreadable_.append(path);
        }
    }

    // The lines of the table, one per first name, in the order of the first file.
    QList<NameLine> groups;
    for (const SortLeft &left : std::as_const(plan_.unsorted)) {
        if (unreadable.contains(left.path))
            continue;
        if (left.reason == UnsortedReason::NoArtist) {
            noArtist_.append(left.path);
            continue;
        }
        const TrackInfo &info = tracks_.value(left.path).info;
        const QString lookedUp = sortingArtist(info.albumArtist, info.artist);
        const QString first = firstName(mainArtist(lookedUp, &table_));
        const QString key = normalizeName(first);
        bool found = false;
        for (NameLine &group : groups) {
            if (group.key == key) {
                group.paths.append(left.path);
                found = true;
                break;
            }
        }
        if (found)
            continue;
        NameLine group;
        group.key = key;
        group.lookedUp = lookedUp;
        group.firstName = first;
        group.reason = left.reason;
        group.paths.append(left.path);
        if (left.reason == UnsortedReason::InvalidPlace) {
            // The line the lookup used: the full name first, else the last line of the first name.
            const QString full = normalizeName(lookedUp);
            const QList<ArtistEntry> entries = artists_.entries();
            const ArtistEntry *winner = nullptr;
            for (const ArtistEntry &entry : entries) {
                if (entry.key == full) {
                    winner = &entry;
                    break;
                }
            }
            if (!winner) {
                for (const ArtistEntry &entry : entries) {
                    if (entry.key == key)
                        winner = &entry;
                }
            }
            if (winner) {
                group.tableLine = winner->line;
                group.tableName = winner->name;
                invalidPlaces_.insert(key, winner->place);
            }
        }
        groups.append(group);
    }

    if (!groups.isEmpty()) {
        heading(ltr("Not in the artist table"));
        for (NameLine &group : groups) {
            buildNameLine(group, content_);
            layout->addWidget(group.title->parentWidget());
        }
        lines_ = groups;
        for (int i = 0; i < lines_.size(); ++i)
            updateLine(i);
    }
    if (!noArtist_.isEmpty()) {
        heading(ltr("No artist tag"));
        for (const QString &path : std::as_const(noArtist_)) {
            auto *row = new QWidget(content_);
            auto *rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(12, 0, 0, 0);
            auto *label = new QLabel(path, row);
            label->setFont(fontFor(TextStyle::Body));
            rowLayout->addWidget(label, 1);
            auto *edit = new QPushButton(ltr("Edit tags"), row);
            edit->setProperty("role", QStringLiteral("secondary"));
            edit->setFont(fontFor(TextStyle::Button));
            const int index = int(editButtons_.size());
            connect(edit, &QPushButton::clicked, this, [this, index] { editTags(index); });
            editButtons_.append(edit);
            rowLayout->addWidget(edit);
            layout->addWidget(row);
        }
    }
    if (!plan_.duplicates.isEmpty()) {
        heading(ltr("Already in the library"));
        for (const SortDuplicate &duplicate : std::as_const(plan_.duplicates)) {
            auto *row = new QWidget(content_);
            auto *rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(12, 0, 0, 0);
            auto *texts = new QVBoxLayout();
            auto *first = new QLabel(duplicate.path, row);
            first->setFont(fontFor(TextStyle::Body));
            auto *second = new QLabel(duplicate.existing, row);
            second->setFont(fontFor(TextStyle::Secondary));
            second->setProperty("role", QStringLiteral("secondary"));
            texts->addWidget(first);
            texts->addWidget(second);
            rowLayout->addLayout(texts, 1);
            DuplicateLine line;
            line.duplicate = duplicate;
            line.showBoth = new QPushButton(ltr("Show both"), row);
            line.remove = new QPushButton(ltr("Remove"), row);
            for (QPushButton *button : {line.showBoth, line.remove}) {
                button->setProperty("role", QStringLiteral("secondary"));
                button->setFont(fontFor(TextStyle::Button));
                rowLayout->addWidget(button);
            }
            const int index = int(duplicates_.size());
            connect(line.showBoth, &QPushButton::clicked, this, [this, index] { showBoth(index); });
            connect(line.remove, &QPushButton::clicked, this,
                    [this, index] { removeDuplicate(index); });
            duplicates_.append(line);
            layout->addWidget(row);
        }
    }
    if (!unreadable_.isEmpty()) {
        heading(ltr("Cannot be read"));
        for (const QString &path : std::as_const(unreadable_)) {
            auto *row = new QWidget(content_);
            auto *rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(12, 0, 0, 0);
            auto *label = new QLabel(path, row);
            label->setFont(fontFor(TextStyle::Body));
            rowLayout->addWidget(label, 1);
            auto *show = new QPushButton(ltr("Show"), row);
            show->setProperty("role", QStringLiteral("secondary"));
            show->setFont(fontFor(TextStyle::Button));
            const int index = int(showButtons_.size());
            connect(show, &QPushButton::clicked, this, [this, index] { showUnreadable(index); });
            showButtons_.append(show);
            rowLayout->addWidget(show);
            layout->addWidget(row);
        }
    }
    layout->addStretch(1);
    scroll_->setWidget(content_);
    updateButtons();
}

void ToSortPage::buildNameLine(NameLine &line, QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(12, 0, 0, 0);
    boxLayout->setSpacing(2);
    auto *row = new QHBoxLayout();
    line.title = new QLabel(line.lookedUp, box);
    line.title->setFont(fontFor(TextStyle::Body));
    line.title->setMinimumWidth(140);
    line.count = new QLabel(filesText(int(line.paths.size())), box);
    line.count->setFont(fontFor(TextStyle::Secondary));
    line.count->setProperty("role", QStringLiteral("secondary"));
    line.title->setAccessibleName(QStringLiteral("%1, %2").arg(line.lookedUp, line.count->text()));
    line.name = new QLineEdit(line.firstName, box);
    line.name->setFont(fontFor(TextStyle::Body));
    line.name->setAccessibleName(ltr("Name for %1").arg(line.lookedUp));
    line.genre = new QComboBox(box);
    line.genre->setFont(fontFor(TextStyle::Body));
    line.genre->setAccessibleName(ltr("Genre for %1").arg(line.lookedUp));
    line.language = new QComboBox(box);
    line.language->setFont(fontFor(TextStyle::Body));
    line.language->setAccessibleName(ltr("Language for %1").arg(line.lookedUp));
    line.genre->addItem(QString());
    line.genre->addItems(settings_.genres);
    line.language->addItem(QString());
    line.language->addItems(settings_.languages);
    line.sort = new QPushButton(ltr("Sort"), box);
    line.sort->setProperty("role", QStringLiteral("primary"));
    line.sort->setFont(fontFor(TextStyle::Button));
    line.sort->setAccessibleName(ltr("Sort %1").arg(line.lookedUp));
    row->addWidget(line.title);
    row->addWidget(line.count);
    row->addWidget(line.name, 1);
    row->addWidget(line.genre);
    row->addWidget(line.language);
    row->addWidget(line.sort);
    boxLayout->addLayout(row);

    // `invalid-place`: the parts of the place of the line that are in the lists are filled in.
    if (line.reason == UnsortedReason::InvalidPlace && line.tableLine >= 0) {
        const QString place = invalidPlaces_.value(line.key);
        line.note = new QLabel(
            ltr("The line of the table names %1, which is not in your lists.").arg(place), box);
        line.note->setFont(fontFor(TextStyle::Secondary));
        line.note->setProperty("role", QStringLiteral("secondary"));
        line.note->setWordWrap(true);
        boxLayout->addWidget(line.note);
        const QStringList parts = place.split(QLatin1Char('/'));
        if (parts.size() == 2) {
            const int genre = line.genre->findText(parts.at(0));
            if (genre > 0)
                line.genre->setCurrentIndex(genre);
            const int language = line.language->findText(parts.at(1));
            if (language > 0)
                line.language->setCurrentIndex(language);
        }
    }
    const auto typed = typed_.constFind(line.key);
    if (typed != typed_.constEnd()) {
        line.name->setText(typed->name);
        const int genre = line.genre->findText(typed->genre);
        if (genre >= 0)
            line.genre->setCurrentIndex(genre);
        const int language = line.language->findText(typed->language);
        if (language >= 0)
            line.language->setCurrentIndex(language);
    }
    const QString key = line.key;
    const auto changed = [this, key] {
        for (int i = 0; i < lines_.size(); ++i) {
            if (lines_[i].key == key)
                updateLine(i);
        }
    };
    connect(line.name, &QLineEdit::textChanged, this, changed);
    connect(line.genre, &QComboBox::currentIndexChanged, this, changed);
    connect(line.language, &QComboBox::currentIndexChanged, this, changed);
    connect(line.name, &QLineEdit::returnPressed, line.sort, &QPushButton::click);
    connect(line.sort, &QPushButton::clicked, this, [this, key] {
        for (int i = 0; i < lines_.size(); ++i) {
            if (lines_[i].key == key)
                sortLine(i);
        }
    });
}

bool ToSortPage::nameValid(const QString &name)
{
    const QString trimmed = name.trimmed();
    return !trimmed.isEmpty() && !trimmed.startsWith(QLatin1Char('#')) &&
           !trimmed.contains(QLatin1Char('\t')) && !trimmed.contains(QLatin1Char('\n')) &&
           !trimmed.contains(QLatin1Char('\r'));
}

void ToSortPage::updateLine(int index)
{
    const NameLine &line = lines_.at(index);
    line.sort->setEnabled(!sorting_ && nameValid(line.name->text()) &&
                          line.genre->currentIndex() > 0 && line.language->currentIndex() > 0);
}

void ToSortPage::updateButtons()
{
    sortAll_->setEnabled(!sorting_ && !plan_.moves.isEmpty());
    for (int i = 0; i < lines_.size(); ++i)
        updateLine(i);
}

QString ToSortPage::absolute(const QString &relative) const
{
    return QDir(controller_->folder()).filePath(relative);
}

QString ToSortPage::inboxName(const QString &path) const
{
    const QString prefix = areaFolder(Area::Inbox) + QLatin1Char('/');
    return path.startsWith(prefix) ? path.mid(prefix.size()) : path;
}

void ToSortPage::sortInbox()
{
    if (sorting_ || plan_.moves.isEmpty())
        return;
    startSort({}, true);
}

void ToSortPage::startSort(const QStringList &paths, bool whole)
{
    LibraryWorker *worker = controller_->worker();
    if (!worker)
        return;
    sorting_ = true;
    summary_->hide();
    failed_->hide();
    controller_->showJob(ltr("Sorting"));
    updateButtons();
    sortJobId_ = whole ? worker->requestSort() : worker->requestSort(paths);
}

void ToSortPage::sortLine(int index)
{
    if (index < 0 || index >= lines_.size() || sorting_)
        return;
    const NameLine &line = lines_.at(index);
    if (!nameValid(line.name->text()) || line.genre->currentIndex() <= 0 ||
        line.language->currentIndex() <= 0)
        return;
    runTableChange(line, line.name->text().trimmed(),
                   Place{line.genre->currentText(), line.language->currentText()});
}

void ToSortPage::runTableChange(const NameLine &line, const QString &name, const Place &place)
{
    LibraryWorker *worker = controller_->worker();
    if (!worker)
        return;
    sorting_ = true;
    tableJobRuns_ = true;
    summary_->hide();
    failed_->hide();
    controller_->showJob(ltr("Sorting"));
    updateButtons();

    // The place of the line found is replaced, unless the name was changed (section 8.2).
    const bool replace = line.reason == UnsortedReason::InvalidPlace && line.tableLine >= 0 &&
                         name == line.firstName.trimmed();
    const int tableLine = line.tableLine;
    const QString tableName = line.tableName;
    const QStringList paths = line.paths;
    const FileStamp expected = artistsStamp_;
    tableJobId_ = worker->runJob(
        [this, worker, replace, tableLine, tableName, name, place, paths,
         expected](LibraryCache &, const QString &root) {
            QString refusal;
            QString problem;
            const LibrarySettings::LoadResult loaded = LibrarySettings::load(root);
            if (loaded.status == LibrarySettings::Status::Broken) {
                refusal = QStringLiteral("settings");
                problem = loaded.problem.text();
            } else if (stampOf(root, QStringLiteral("Artists.tsv")) != expected) {
                refusal = QStringLiteral("changed-outside");
            }
            int added = 0, changed = 0;
            if (refusal.isEmpty()) {
                const QString path = QDir(root).filePath(QStringLiteral("Artists.tsv"));
                QFile in(path);
                ArtistFile table = in.open(QIODevice::ReadOnly)
                                       ? ArtistFile::fromBytes(in.readAll())
                                       : ArtistFile::fromBytes({});
                in.close();
                if (replace)
                    changed = table.edit(tableLine, tableName, place) ? 1 : 0;
                else
                    added = table.add(name, place) >= 0 ? 1 : 0;
                QSaveFile out(path);
                if (added + changed == 0 || !out.open(QIODevice::WriteOnly) ||
                    out.write(table.toBytes()) < 0 || !out.commit())
                    refusal = QStringLiteral("write");
            }
            if (refusal.isEmpty()) {
                emit worker->logLine(journal::Level::Info,
                                     QStringLiteral("artists: %1 added, %2 changed, 0 removed")
                                         .arg(added)
                                         .arg(changed));
            } else {
                emit worker->logLine(journal::Level::Warning,
                                     QStringLiteral("rules change refused: %1").arg(refusal));
            }
            QMetaObject::invokeMethod(
                this, [this, refusal, problem, paths] { onTableDone(refusal, problem, paths); },
                Qt::QueuedConnection);
        },
        true);
}

void ToSortPage::onTableDone(const QString &refusal, const QString &problem,
                             const QStringList &paths)
{
    if (!tableJobRuns_)
        return;
    tableJobRuns_ = false;
    LibraryWorker *worker = controller_->worker();
    if (!refusal.isEmpty() || !worker) {
        sorting_ = false;
        controller_->clearJob();
        if (refusal == QLatin1String("changed-outside"))
            failed_->setText(
                ltr("%1 was changed outside TacetOS. It was read again: make your change again.")
                    .arg(QStringLiteral("Artists.tsv")));
        else if (refusal == QLatin1String("settings"))
            failed_->setText(ltr("Library.json cannot be used: %1.").arg(problem));
        else
            failed_->setText(ltr("Artists.tsv could not be written."));
        failed_->show();
        updateButtons();
        reload();
        return;
    }
    sortJobId_ = worker->requestSort(paths);
}

void ToSortPage::onSortFinished(const SortReport &report)
{
    if (!sorting_ || tableJobRuns_)
        return;
    sorting_ = false;
    controller_->clearJob();
    if (report.refused()) {
        QString text;
        if (report.refusal == QLatin1String("settings"))
            text = ltr("Library.json cannot be used: %1.").arg(report.problem);
        else if (report.refusal == QLatin1String("root-missing"))
            text = ltr("The music folder is gone.");
        else if (report.refusal == QLatin1String("sync-running"))
            text = ltr("A sync to an iPod is running. Try again when it ends.");
        else
            text = ltr("The folders of the library could not be made.");
        summary_->setText(text);
        setRole(summary_, "danger");
        summary_->show();
        failed_->hide();
        // No scan follows a refused sort.
        reload();
    } else {
        QStringList parts;
        if (report.sorted > 0)
            parts << ltr("%1 sorted").arg(report.sorted);
        if (report.unsorted > 0)
            parts << ltr("%1 left").arg(report.unsorted);
        if (report.duplicates > 0)
            parts << ltr("%1 already in the library").arg(report.duplicates);
        if (parts.isEmpty())
            parts << ltr("%1 sorted").arg(0);
        summary_->setText(parts.join(QStringLiteral(", ")) + QLatin1Char('.'));
        setRole(summary_, "");
        summary_->show();
        failed_->setText(ltr("%1 could not be moved.").arg(report.failed));
        failed_->setVisible(report.failed > 0);
    }
    updateButtons();
    emit sortDone();
}

void ToSortPage::editTags(int index)
{
    if (index < 0 || index >= noArtist_.size())
        return;
    const auto track = tracks_.constFind(noArtist_.at(index));
    if (track != tracks_.constEnd())
        emit editRequested({*track});
}

void ToSortPage::openFolder(const QString &folder)
{
    if (folderOpener_)
        folderOpener_(folder);
}

void ToSortPage::showBoth(int index)
{
    if (index < 0 || index >= duplicates_.size())
        return;
    const SortDuplicate &duplicate = duplicates_.at(index).duplicate;
    const QString first = QFileInfo(absolute(duplicate.path)).absolutePath();
    const QString second = QFileInfo(absolute(duplicate.existing)).absolutePath();
    openFolder(first);
    if (second != first)
        openFolder(second);
}

void ToSortPage::showUnreadable(int index)
{
    if (index < 0 || index >= unreadable_.size())
        return;
    openFolder(QFileInfo(absolute(unreadable_.at(index))).absolutePath());
}

void ToSortPage::showInbox()
{
    openFolder(absolute(areaFolder(Area::Inbox)));
}

int ToSortPage::ask(const QString &text, const QStringList &buttons)
{
    if (asker_)
        return asker_(text, buttons);
    QMessageBox box(this);
    box.setText(text);
    QList<QAbstractButton *> added;
    for (const QString &name : buttons)
        added.append(box.addButton(name, QMessageBox::AcceptRole));
    QAbstractButton *cancel = box.addButton(ltr("Cancel"), QMessageBox::RejectRole);
    box.setEscapeButton(cancel);
    box.exec();
    return int(added.indexOf(box.clickedButton()));
}

void ToSortPage::removeDuplicate(int index)
{
    if (index < 0 || index >= duplicates_.size())
        return;
    LibraryWorker *worker = controller_->worker();
    const QString path = duplicates_.at(index).duplicate.path;
    if (ask(ltr("Move To Add/%1 to the trash? The copy in your library stays.")
                .arg(inboxName(path)),
            {ltr("Move to the trash")}) != 0)
        return;
    QString error;
    if (!trasher_(absolute(path), &error)) {
        if (worker)
            emit worker->logLine(journal::Level::Warning,
                                 QStringLiteral("duplicate not moved to trash: %1").arg(error));
        const QString text =
            ltr("This file cannot go to the trash: %1. Remove it yourself if you do not want it.")
                .arg(error);
        if (notifier_)
            notifier_(text);
        else
            QMessageBox::warning(this, QString(), text);
        return;
    }
    if (worker) {
        emit worker->logLine(journal::Level::Info, QStringLiteral("duplicate moved to trash"));
        worker->requestScan(QStringLiteral("own"));
    }
}

} // namespace tacetos
