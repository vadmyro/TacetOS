// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "sync/syncwindow.h"

#include "library/librarycontroller.h"
#include "sync/sources.h"
#include "sync/syncmanager.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QFile>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace tacetos {

namespace {

QLabel *makeLabel(const QString &name, QWidget *parent, const char *role = nullptr)
{
    auto *label = new QLabel(parent);
    label->setObjectName(name);
    label->setWordWrap(true);
    if (role)
        label->setProperty("role", QString::fromLatin1(role));
    return label;
}

QPushButton *makeButton(const QString &name, const QString &text, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setObjectName(name);
    button->setAccessibleName(text);
    button->setProperty("role", QStringLiteral("secondary"));
    return button;
}

// The main button of the footer is the one with the role `primary`.
void setMain(QPushButton *button, bool main)
{
    button->setProperty("role", main ? QStringLiteral("primary") : QStringLiteral("secondary"));
    button->style()->unpolish(button);
    button->style()->polish(button);
}

QListWidget *makeList(const QString &name, QWidget *parent)
{
    auto *list = new QListWidget(parent);
    list->setObjectName(name);
    list->setVisible(false);
    list->setMaximumHeight(140);
    return list;
}

// Section 17.7: the command that installs ffmpeg on this system, empty when there is none.
QString ffmpegCommand()
{
#if defined(Q_OS_WIN)
    return sync::installCommand(sync::HostSystem::Windows, {});
#elif defined(Q_OS_MACOS)
    return sync::installCommand(sync::HostSystem::MacOs, {});
#else
    for (const char *name : {"/etc/os-release", "/usr/lib/os-release"}) {
        QFile file(QString::fromLatin1(name));
        if (file.open(QIODevice::ReadOnly))
            return sync::installCommand(sync::HostSystem::Linux, QString::fromUtf8(file.readAll()));
    }
    return sync::installCommand(sync::HostSystem::Linux, {});
#endif
}

} // namespace

SyncWindow::SyncWindow(SyncManager &manager, const QString &port, const QString &name,
                       const QString &key, QWidget *parent)
    : QWidget(parent, Qt::Window), manager_(manager), port_(port), key_(key)
{
    setObjectName(QStringLiteral("syncWindow"));
    setWindowTitle(tr("Sync: %1").arg(name));
    resize(640, 480);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *header = new QWidget(this);
    header->setFixedHeight(72);
    auto *headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(24, 8, 24, 8);
    auto *title = makeLabel(QStringLiteral("syncTitle"), header);
    title->setText(tr("Sync: %1").arg(name));
    QFont font = title->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.3);
    title->setFont(font);
    headerLayout->addWidget(title);
    root->addWidget(header);

    pages_ = new QStackedWidget(this);
    pages_->setObjectName(QStringLiteral("syncPages"));
    buildPages(pages_);
    root->addWidget(pages_, 1);

    auto *footer = new QWidget(this);
    footer->setFixedHeight(64);
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(24, 0, 24, 0);
    stop_ = makeButton(QStringLiteral("syncStop"), tr("Stop"), footer);
    syncAgain_ = makeButton(QStringLiteral("syncAgain"), tr("Sync again"), footer);
    ejectButton_ = makeButton(QStringLiteral("syncEject"), tr("Eject"), footer);
    close_ = makeButton(QStringLiteral("syncClose"), tr("Close"), footer);
    sync_ = makeButton(QStringLiteral("syncGo"), tr("Sync"), footer);
    goToLibrary_ = makeButton(QStringLiteral("syncGoToLibrary"), tr("Go to the library"), footer);
    footerLayout->addStretch(1);
    for (QPushButton *button : {stop_, syncAgain_, ejectButton_, close_, sync_, goToLibrary_})
        footerLayout->addWidget(button);
    root->addWidget(footer);

    connect(close_, &QPushButton::clicked, this, &QWidget::close);
    connect(sync_, &QPushButton::clicked, this, &SyncWindow::onSyncClicked);
    connect(syncAgain_, &QPushButton::clicked, this, &SyncWindow::refresh);
    connect(stop_, &QPushButton::clicked, &manager_, &SyncManager::stopRun);
    connect(ejectButton_, &QPushButton::clicked, this, [this] {
        if (!manager_.ipodPresent(port_))
            return;
        ejectedByUser_ = true;
        manager_.clearEject(port_);
        manager_.eject(port_);
    });
    connect(goToLibrary_, &QPushButton::clicked, this, [this] {
        manager_.requestLibrary();
        close();
    });
    connect(mirror_, &QCheckBox::toggled, this, [this](bool on) {
        manager_.setMirror(key_, on);
        refresh();
    });
    connect(eject_, &QCheckBox::toggled, this, [this](bool on) { manager_.setEject(key_, on); });
    connect(saveSpace_, &QCheckBox::toggled, this, [this](bool on) {
        manager_.setSaveSpace(key_, on);
        refresh();
    });
    connect(copyCommand_, &QPushButton::clicked, this,
            [this] { QGuiApplication::clipboard()->setText(command_->text()); });
    connect(checkAgain_, &QPushButton::clicked, this, &SyncWindow::checkAgain);
    connect(toSortShow_, &QPushButton::clicked, &manager_, &SyncManager::requestToSort);
    connect(&manager_, &SyncManager::syncProgress, this, &SyncWindow::onProgress);
    connect(&manager_, &SyncManager::runFinished, this, &SyncWindow::onFinished);
    connect(&manager_, &SyncManager::ejectChanged, this, &SyncWindow::onEject);
    connect(&manager_, &SyncManager::ipodGone, this, &SyncWindow::onIpodGone);

    QSignalBlocker blockMirror(mirror_);
    QSignalBlocker blockEject(eject_);
    mirror_->setChecked(manager_.mirrorFor(key_));
    eject_->setChecked(manager_.ejectFor(key_));
    eject_->setVisible(manager_.ejectAvailable());
    QSignalBlocker blockSaveSpace(saveSpace_);
    saveSpace_->setChecked(manager_.saveSpaceFor(key_));

    // A missing ffmpeg is looked for again each time a window opens (section 17.7).
    manager_.converter(true);
    refresh();
}

SyncWindow::~SyncWindow()
{
    // The threads that make a plan end by themselves; their result goes nowhere.
    ++generation_;
    const QList<QThread *> threads = findChildren<QThread *>(Qt::FindDirectChildrenOnly);
    for (QThread *thread : threads)
        thread->wait();
}

void SyncWindow::buildPages(QStackedWidget *pages)
{
    // The order is the one of `Page`.
    auto *comparing = new QWidget(pages);
    auto *comparingLayout = new QVBoxLayout(comparing);
    comparingLayout->setContentsMargins(24, 16, 24, 16);
    comparing_ = makeLabel(QStringLiteral("syncComparing"), comparing);
    comparing_->setText(tr("Comparing your library with the iPod..."));
    auto *indeterminate = new QProgressBar(comparing);
    indeterminate->setObjectName(QStringLiteral("syncComparingBar"));
    indeterminate->setRange(0, 0);
    indeterminate->setTextVisible(false);
    indeterminate->setFixedHeight(6);
    comparingLayout->addWidget(comparing_);
    comparingLayout->addWidget(indeterminate);
    comparingLayout->addStretch(1);
    pages->addWidget(comparing);

    auto *library = new QWidget(pages);
    auto *libraryLayout = new QVBoxLayout(library);
    libraryLayout->setContentsMargins(24, 16, 24, 16);
    libraryText_ = makeLabel(QStringLiteral("syncLibraryText"), library);
    libraryLayout->addWidget(libraryText_);
    libraryLayout->addStretch(1);
    pages->addWidget(library);

    auto *preview = new QWidget(pages);
    auto *previewLayout = new QVBoxLayout(preview);
    previewLayout->setContentsMargins(24, 16, 24, 16);
    changed_ = makeLabel(QStringLiteral("syncChanged"), preview, "danger");
    changed_->setText(tr("The library or the iPod changed. Check the list again."));
    changed_->setVisible(false);
    upToDate_ = makeLabel(QStringLiteral("syncUpToDate"), preview);
    upToDate_->setText(tr("The iPod is up to date."));
    upToDate_->setVisible(false);
    previewLayout->addWidget(changed_);
    previewLayout->addWidget(upToDate_);
    databaseLine_ = makeLabel(QStringLiteral("syncDatabaseLine"), preview);
    databaseLine_->setText(tr("Music database: to update"));
    databaseLine_->setVisible(false);
    previewLayout->addWidget(databaseLine_);
    copyRow_ = makeRow(QStringLiteral("syncRowCopy"), tr("To copy"), false, preview);
    replaceRow_ = makeRow(QStringLiteral("syncRowReplace"), tr("To replace"), false, preview);
    convertRow_ = makeRow(QStringLiteral("syncRowConvert"), tr("To convert"), false, preview);
    removeRow_ = makeRow(QStringLiteral("syncRowRemove"), tr("To remove"), true, preview);
    skippedRow_ = makeRow(QStringLiteral("syncRowSkipped"), tr("Not sent"), true, preview);
    sameRow_ = makeRow(QStringLiteral("syncRowSame"), tr("Up to date"), false, preview);
    // The whole line is its name: the count comes with each plan.
    playlistsRow_ = makeRow(QStringLiteral("syncRowPlaylists"), {}, true, preview);
    for (Row *row : {&copyRow_, &replaceRow_, &convertRow_, &removeRow_, &skippedRow_, &sameRow_,
                     &playlistsRow_}) {
        previewLayout->addWidget(row->widget);
        if (row->list)
            previewLayout->addWidget(row->list);
    }
    after_ = makeLabel(QStringLiteral("syncAfter"), preview);
    noSpace_ = makeLabel(QStringLiteral("syncNoSpace"), preview, "danger");
    noSpace_->setVisible(false);
    mirror_ = new QCheckBox(tr("Remove from the iPod what is no longer in the library"), preview);
    mirror_->setObjectName(QStringLiteral("syncMirror"));
    eject_ = new QCheckBox(tr("Eject the iPod when the sync is done"), preview);
    eject_->setObjectName(QStringLiteral("syncEjectBox"));
    saveSpace_ =
        new QCheckBox(tr("Save space: send lossless files (FLAC, ALAC, WAV...) as MP3"), preview);
    saveSpace_->setObjectName(QStringLiteral("syncSaveSpace"));
    spaceNeedsFfmpeg_ = makeLabel(QStringLiteral("syncSpaceNeedsFfmpeg"), preview, "danger");
    spaceNeedsFfmpeg_->setText(tr("Saving space needs ffmpeg with MP3 support."));
    needFfmpeg_ = makeLabel(QStringLiteral("syncNeedFfmpeg"), preview);
    install_ = new QWidget(preview);
    install_->setObjectName(QStringLiteral("syncInstall"));
    auto *installLayout = new QHBoxLayout(install_);
    installLayout->setContentsMargins(0, 0, 0, 0);
    command_ = makeLabel(QStringLiteral("syncCommand"), install_);
    command_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    copyCommand_ = makeButton(QStringLiteral("syncCopyCommand"), tr("Copy"), install_);
    checkAgain_ = makeButton(QStringLiteral("syncCheckAgain"), tr("Check again"), install_);
    installLayout->addWidget(command_, 1);
    installLayout->addWidget(copyCommand_);
    installLayout->addWidget(checkAgain_);
    auto *toSortLine = new QWidget(preview);
    auto *toSortLayout = new QHBoxLayout(toSortLine);
    toSortLayout->setContentsMargins(0, 0, 0, 0);
    toSortText_ = makeLabel(QStringLiteral("syncToSortText"), toSortLine);
    toSortShow_ = makeButton(QStringLiteral("syncToSortShow"), tr("Show To sort"), toSortLine);
    toSortLayout->addWidget(toSortText_, 1);
    toSortLayout->addWidget(toSortShow_);
    toSortLine->setObjectName(QStringLiteral("syncToSort"));
    previewLayout->addWidget(after_);
    previewLayout->addWidget(noSpace_);
    previewLayout->addWidget(mirror_);
    previewLayout->addWidget(saveSpace_);
    previewLayout->addWidget(spaceNeedsFfmpeg_);
    previewLayout->addWidget(needFfmpeg_);
    previewLayout->addWidget(install_);
    previewLayout->addWidget(eject_);
    previewLayout->addWidget(toSortLine);
    previewLayout->addStretch(1);
    pages->addWidget(preview);

    auto *run = new QWidget(pages);
    auto *runLayout = new QVBoxLayout(run);
    runLayout->setContentsMargins(24, 16, 24, 16);
    phase_ = makeLabel(QStringLiteral("syncPhase"), run);
    bar_ = new QProgressBar(run);
    bar_->setObjectName(QStringLiteral("syncBar"));
    bar_->setRange(0, 1000);
    bar_->setTextVisible(false);
    counts_ = makeLabel(QStringLiteral("syncCounts"), run);
    timeLeft_ = makeLabel(QStringLiteral("syncTimeLeft"), run);
    current_ = makeLabel(QStringLiteral("syncCurrent"), run, "secondary");
    current_->setWordWrap(false);
    runLayout->addWidget(phase_);
    runLayout->addWidget(bar_);
    runLayout->addWidget(counts_);
    runLayout->addWidget(timeLeft_);
    runLayout->addWidget(current_);
    runLayout->addStretch(1);
    pages->addWidget(run);

    auto *end = new QWidget(pages);
    auto *endLayout = new QVBoxLayout(end);
    endLayout->setContentsMargins(24, 16, 24, 16);
    endFirst_ = makeLabel(QStringLiteral("syncEndFirst"), end);
    endCounts_ = makeLabel(QStringLiteral("syncEndCounts"), end);
    endSpace_ = makeLabel(QStringLiteral("syncEndSpace"), end, "secondary");
    endFailures_ = makeList(QStringLiteral("syncEndFailures"), end);
    endDatabase_ = makeLabel(QStringLiteral("syncEndDatabase"), end, "danger");
    endDatabase_->setVisible(false);
    endEject_ = makeLabel(QStringLiteral("syncEndEject"), end);
    endLayout->addWidget(endFirst_);
    endLayout->addWidget(endCounts_);
    endLayout->addWidget(endFailures_);
    endLayout->addWidget(endDatabase_);
    endLayout->addWidget(endSpace_);
    endLayout->addWidget(endEject_);
    endLayout->addStretch(1);
    pages->addWidget(end);

    auto *gone = new QWidget(pages);
    auto *goneLayout = new QVBoxLayout(gone);
    goneLayout->setContentsMargins(24, 16, 24, 16);
    auto *goneText = makeLabel(QStringLiteral("syncUnplugged"), gone);
    goneText->setText(tr("The iPod was unplugged."));
    goneLayout->addWidget(goneText);
    goneLayout->addStretch(1);
    pages->addWidget(gone);
}

SyncWindow::Row SyncWindow::makeRow(const QString &objectName, const QString &title, bool withShow,
                                    QWidget *parent)
{
    Row row;
    row.widget = new QWidget(parent);
    row.widget->setObjectName(objectName);
    auto *layout = new QHBoxLayout(row.widget);
    layout->setContentsMargins(0, 0, 0, 0);
    row.name = makeLabel(objectName + QStringLiteral("Name"), row.widget);
    row.name->setText(title);
    row.name->setMinimumWidth(110);
    row.value = makeLabel(objectName + QStringLiteral("Value"), row.widget);
    layout->addWidget(row.name);
    layout->addWidget(row.value, 1);
    if (withShow) {
        row.show = makeButton(objectName + QStringLiteral("Show"), tr("Show"), row.widget);
        row.list = makeList(objectName + QStringLiteral("List"), parent);
        layout->addWidget(row.show);
        QListWidget *list = row.list;
        connect(row.show, &QPushButton::clicked, this,
                [list] { list->setVisible(!list->isVisibleTo(list->parentWidget())); });
    }
    return row;
}

void SyncWindow::bringToFront()
{
    show();
    raise();
    activateWindow();
}

QString SyncWindow::sizeText(qint64 bytes)
{
    const auto unit = [bytes](double size, const char *name) {
        return QString::number(static_cast<double>(bytes) / size, 'f', 1) + QLatin1Char(' ') +
               QLatin1String(name);
    };
    if (bytes >= 1000LL * 1000 * 1000)
        return unit(1e9, "GB");
    if (bytes >= 1000LL * 1000)
        return unit(1e6, "MB");
    return unit(1e3, "KB");
}

QString SyncWindow::timeLeftText(qint64 copyingMs, qint64 bytesDone, qint64 bytesTotal)
{
    if (copyingMs < sync::kEtaAfterSeconds * 1000LL || bytesDone <= 0)
        return {};
    const double rate = static_cast<double>(bytesDone) / static_cast<double>(copyingMs);
    const double leftMs = static_cast<double>(std::max<qint64>(0, bytesTotal - bytesDone)) / rate;
    const qint64 minutes = static_cast<qint64>(std::ceil(leftMs / 60000.0));
    if (minutes <= 1)
        return tr("Less than a minute left");
    return tr("About %n minutes left", nullptr, static_cast<int>(minutes));
}

void SyncWindow::showPage(Page page)
{
    page_ = page;
    pages_->setCurrentIndex(static_cast<int>(page));
    const bool preview = page == Page::Preview;
    const bool end = page == Page::End;
    stop_->setVisible(page == Page::Running);
    close_->setVisible(page != Page::Running);
    sync_->setVisible(preview && !plan_.isEmpty());
    goToLibrary_->setVisible(page == Page::LibraryNotReady);
    syncAgain_->setVisible(false);
    ejectButton_->setVisible(false);
    setMain(close_, end || page == Page::Unplugged);
    setMain(sync_, true);
    setMain(goToLibrary_, true);
    const bool ejectMain =
        preview && plan_.isEmpty() && manager_.ejectAvailable() && manager_.ipodPresent(port_);
    setMain(ejectButton_, ejectMain);
    ejectButton_->setVisible(ejectMain);
    // The main button is the last one on the right: Eject goes after Close when it is the main
    // one (section 9.2), before it otherwise (section 9.3).
    auto *footer = static_cast<QBoxLayout *>(close_->parentWidget()->layout());
    footer->removeWidget(ejectButton_);
    footer->insertWidget(footer->indexOf(close_) + (ejectMain ? 1 : 0), ejectButton_);
}

void SyncWindow::showLibraryNotReady(bool unavailable)
{
    libraryText_->setText(unavailable ? tr("Your music folder cannot be found.")
                                      : tr("Choose your music folder first."));
    showPage(Page::LibraryNotReady);
}

// Section 9.2: the plan is made in a thread of its own, the pages follow.
void SyncWindow::refresh()
{
    if (page_ == Page::Running)
        return;
    changed_->setVisible(false);
    if (!manager_.ipodPresent(port_)) {
        showPage(Page::Unplugged);
        return;
    }
    const library::LibraryState state = manager_.library().state();
    if (state != library::LibraryState::Ready) {
        showLibraryNotReady(state == library::LibraryState::Unavailable);
        return;
    }
    showPage(Page::Comparing);
    const int generation = ++generation_;
    const QString root = manager_.library().folder();
    const QString mount = manager_.mountPointOf(port_);
    const bool mirror = mirror_->isChecked();
    const sync::PlaylistSources playlists = manager_.playlistSources(port_);
    converterFound_ = manager_.converter().found();
    const sync::SourceOptions options{saveSpace_->isChecked() && converterFound_, converterFound_};
    const QString convertFolder = manager_.convertFolder();
    const sync::DatabaseSettings database = manager_.databaseSettings(port_);
    // A run writes the index of the cache itself.
    const bool keepProbes = !manager_.running();
    QThread *thread = QThread::create([this, generation, root, mount, mirror, playlists, options,
                                       convertFolder, database, keepProbes] {
        sync::SyncListing library = sync::listLibrary(root);
        sync::ConvertCache cache(convertFolder);
        cache.load();
        sync::applyConversion(library, root, cache, options);
        if (keepProbes)
            cache.save();
        const sync::SyncListing ipod = sync::listIpod(mount);
        sync::SyncPlan plan = sync::planWithPlaylists(library, ipod, mirror, playlists);
        // music-database.md section 11.1: nothing else to do, but the database differs.
        if (plan.isEmpty() && plan.playlistsError.isEmpty() && ipod.readable)
            plan.database =
                sync::databaseNeedsUpdate(sync::buildForIpod(library, ipod, mount, root, database));
        QMetaObject::invokeMethod(
            this,
            [this, generation, plan] {
                if (generation == generation_ && page_ == Page::Comparing)
                    showPlan(plan);
            },
            Qt::QueuedConnection);
    });
    thread->setParent(this);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void SyncWindow::showPlan(const sync::SyncPlan &plan)
{
    plan_ = plan;
    planned_ = true;
    fillRows();
    fillSpace();
    fillConverter();
    const int inbox = manager_.library().inboxCount();
    toSortText_->setText(inbox == 1
                             ? tr("1 file waits in To sort. It is not sent.")
                             : tr("%1 files wait in To sort. They are not sent.").arg(inbox));
    toSortText_->parentWidget()->setVisible(inbox > 0);
    const bool failed = !plan_.playlistsError.isEmpty();
    upToDate_->setText(failed
                           ? tr("The playlists could not be prepared: %1").arg(plan_.playlistsError)
                           : tr("The iPod is up to date."));
    upToDate_->setVisible(failed || plan_.isEmpty());
    databaseLine_->setVisible(!failed && plan_.database);
    if (failed)
        sync_->setEnabled(false);
    showPage(Page::Preview);
}

void SyncWindow::fillRows()
{
    qint64 copySize = 0, replaceSize = 0;
    for (const sync::PlannedFile &file : plan_.copies)
        copySize += file.size;
    for (const sync::PlannedFile &file : plan_.replaces)
        replaceSize += file.size;
    const auto files = [](int n) { return n == 1 ? tr("1 file") : tr("%1 files").arg(n); };
    const auto setRow = [](Row &row, bool shown, const QString &value) {
        row.widget->setVisible(shown);
        row.value->setText(value);
        if (!shown && row.list)
            row.list->setVisible(false);
    };
    const auto sized = [](const QList<sync::PlannedFile> &list, qint64 size) {
        const bool estimate =
            std::any_of(list.begin(), list.end(), [](const auto &file) { return file.estimated; });
        return estimate ? tr("about %1").arg(sizeText(size)) : sizeText(size);
    };
    setRow(copyRow_, !plan_.copies.isEmpty(),
           files(plan_.copies.size()) + QStringLiteral(", ") + sized(plan_.copies, copySize));
    setRow(replaceRow_, !plan_.replaces.isEmpty(),
           files(plan_.replaces.size()) + QStringLiteral(", ") +
               sized(plan_.replaces, replaceSize));
    setRow(convertRow_, plan_.toConvert() > 0, files(plan_.toConvert()));
    setRow(removeRow_, !plan_.removals.isEmpty(), files(plan_.removedFiles()));
    setRow(skippedRow_, !plan_.skipped.isEmpty(), files(plan_.skipped.size()));
    setRow(sameRow_, true, files(plan_.same));

    removeRow_.list->clear();
    for (const sync::PlannedRemoval &removal : plan_.removals) {
        removeRow_.list->addItem(
            !removal.isFolder ? removal.path
            : removal.files == 1
                ? tr("%1 (folder, 1 file)").arg(removal.path)
                : tr("%1 (folder, %2 files)").arg(removal.path, QString::number(removal.files)));
    }
    skippedRow_.list->clear();
    for (const sync::PlannedSkip &skip : plan_.skipped) {
        QString reason;
        switch (skip.reason) {
        case sync::SkipReason::TooBig:
            reason = tr("Too big for the iPod (4 GB or more)");
            break;
        case sync::SkipReason::BadName:
            reason = tr("Name not allowed on the iPod");
            break;
        case sync::SkipReason::NameClash:
            reason = tr("Same name as another file with other capital letters");
            break;
        case sync::SkipReason::TypeClash:
            reason = tr("A file and a folder have the same name");
            break;
        case sync::SkipReason::Link:
            reason = tr("Link, not copied");
            break;
        case sync::SkipReason::Unreadable:
            reason = tr("Folder that cannot be read");
            break;
        case sync::SkipReason::ConvertClash:
            reason = tr("Same name as another file once converted");
            break;
        case sync::SkipReason::NoConverter:
            reason = tr("Needs ffmpeg to be converted");
            break;
        }
        skippedRow_.list->addItem(skip.path + QStringLiteral(": ") + reason);
    }

    int leftOut = 0;
    playlistsRow_.list->clear();
    for (const sync::PlaylistLeftOut &playlist : plan_.playlistsLeftOut) {
        QStringList reasons;
        if (playlist.missing > 0)
            reasons << tr("%1 not in your library").arg(playlist.missing);
        if (playlist.notSent > 0)
            reasons << tr("%1 not sent").arg(playlist.notSent);
        if (playlist.tooLong > 0)
            reasons << tr("%1 path too long").arg(playlist.tooLong);
        leftOut += playlist.missing + playlist.notSent + playlist.tooLong;
        if (!reasons.isEmpty())
            playlistsRow_.list->addItem(playlist.name + QStringLiteral(": ") +
                                        reasons.join(QStringLiteral(", ")));
    }
    playlistsRow_.widget->setVisible(leftOut > 0);
    if (leftOut == 0)
        playlistsRow_.list->setVisible(false);
    playlistsRow_.name->setText(leftOut == 1
                                    ? tr("Playlists: 1 track is not sent")
                                    : tr("Playlists: %1 tracks are not sent").arg(leftOut));
}

void SyncWindow::fillSpace()
{
    const SyncManager::VolumeSpace space = manager_.volumeSpace(port_);
    noSpace_->setVisible(false);
    after_->setVisible(space.total > 0);
    sync_->setEnabled(true);
    if (space.total <= 0)
        return;
    const qint64 cluster = space.cluster > 0 ? space.cluster : sync::kClusterDefault;
    const sync::SpaceCheck check = sync::checkSpace(plan_, space.free, cluster);
    QString left = sizeText(std::max<qint64>(0, space.free - check.needed));
    if (plan_.hasEstimate())
        left = tr("about %1").arg(left);
    after_->setText(tr("After the sync: %1 free of %2").arg(left, sizeText(space.total)));
    if (!check.fits) {
        noSpace_->setText(
            tr("Not enough space on the iPod: %1 more is needed.").arg(sizeText(check.missing)));
        noSpace_->setVisible(true);
        sync_->setEnabled(false);
    }
}

// Section 17.7: what is said when ffmpeg is missing.
void SyncWindow::fillConverter()
{
    const int needed = plan_.skippedCount(sync::SkipReason::NoConverter);
    const bool boxWithout = saveSpace_->isChecked() && !converterFound_;
    const bool show = needed > 0 || boxWithout;
    spaceNeedsFfmpeg_->setVisible(boxWithout);
    needFfmpeg_->setVisible(show);
    install_->setVisible(show);
    if (boxWithout)
        sync_->setEnabled(false);
    if (!show)
        return;
    const QString command = ffmpegCommand();
    QStringList lines;
    if (needed > 0)
        lines << (needed == 1
                      ? tr("1 file needs ffmpeg to be converted. It is not sent.")
                      : tr("%1 files need ffmpeg to be converted. They are not sent.").arg(needed));
    if (command.isEmpty())
        lines << tr("Install ffmpeg with the package manager of your system.");
    needFfmpeg_->setText(lines.join(QLatin1Char('\n')));
    needFfmpeg_->setVisible(!lines.isEmpty());
    command_->setText(command);
    command_->setVisible(!command.isEmpty());
    copyCommand_->setVisible(!command.isEmpty());
}

void SyncWindow::checkAgain()
{
    manager_.converter(true);
    refresh();
}

void SyncWindow::onSyncClicked()
{
    if (page_ != Page::Preview || !sync_->isEnabled())
        return;
    const int removed = mirror_->isChecked() ? plan_.removedFiles() : 0;
    if (removed > 0) {
        bool go = false;
        if (removalAsker_) {
            go = removalAsker_(removed);
        } else {
            QMessageBox box(QMessageBox::Question, QString(),
                            removed == 1
                                ? tr("Remove 1 file from the iPod? It is not in your library. "
                                     "Playlists made on the iPod are never removed.")
                                : tr("Remove %1 files from the iPod? They are not in your "
                                     "library. Playlists made on the iPod are never removed.")
                                      .arg(removed),
                            QMessageBox::NoButton, this);
            QPushButton *remove = box.addButton(tr("Remove and sync"), QMessageBox::AcceptRole);
            box.addButton(tr("Cancel"), QMessageBox::RejectRole);
            box.setDefaultButton(remove);
            box.exec();
            go = box.clickedButton() == remove;
        }
        if (!go)
            return;
    }
    startRun();
}

void SyncWindow::startRun()
{
    copyingStarted_ = false;
    convertingStarted_ = false;
    bar_->setValue(0);
    phase_->setText(tr("Cleaning the iPod"));
    counts_->clear();
    timeLeft_->clear();
    current_->clear();
    showPage(Page::Running);
    if (!manager_.startRun(port_, mirror_->isChecked(), plan_)) {
        // The run did not start (another one runs, or the iPod is not ready): the preview again.
        if (manager_.runningPort() == port_)
            return;
        page_ = Page::Comparing;
        refresh();
    }
}

void SyncWindow::onProgress(const QString &port, const sync::SyncProgress &progress)
{
    if (port != port_ || page_ != Page::Running)
        return;
    switch (progress.phase) {
    case sync::SyncPhase::Planning:
        phase_->setText(tr("Comparing your library with the iPod..."));
        break;
    case sync::SyncPhase::Converting:
        phase_->setText(tr("Converting for the iPod"));
        break;
    case sync::SyncPhase::Cleaning:
        phase_->setText(tr("Cleaning the iPod"));
        break;
    case sync::SyncPhase::Copying:
        phase_->setText(tr("Copying"));
        break;
    case sync::SyncPhase::Database:
        phase_->setText(tr("Writing the music database"));
        break;
    case sync::SyncPhase::Eject:
        phase_->setText(tr("Ejecting"));
        break;
    }
    const bool copying = progress.phase == sync::SyncPhase::Copying;
    if (copying && !copyingStarted_) {
        copyingStarted_ = true;
        copying_.start();
    }
    const double total = progress.bytesTotal > 0 ? progress.bytesTotal : progress.filesTotal;
    const double done = progress.bytesTotal > 0 ? progress.bytesDone : progress.filesDone;
    bar_->setValue(total > 0 ? static_cast<int>(1000.0 * std::min(1.0, done / total)) : 0);
    // The conversions are counted in files, and so is their time left.
    const bool converting = progress.phase == sync::SyncPhase::Converting;
    if (converting && !convertingStarted_) {
        convertingStarted_ = true;
        converting_.start();
    }
    counts_->setVisible(copying || converting);
    timeLeft_->setVisible(copying || converting);
    if (converting) {
        counts_->setText(tr("%1 of %2 files").arg(progress.filesDone).arg(progress.filesTotal));
        timeLeft_->setText(
            timeLeftText(converting_.elapsed(), progress.filesDone, progress.filesTotal));
    }
    if (copying) {
        counts_->setText(tr("%1 of %2 files, %3 of %4")
                             .arg(progress.filesDone)
                             .arg(progress.filesTotal)
                             .arg(sizeText(progress.bytesDone), sizeText(progress.bytesTotal)));
        timeLeft_->setText(
            timeLeftText(copying_.elapsed(), progress.bytesDone, progress.bytesTotal));
    }
    const QString file = progress.current;
    current_->setToolTip(file);
    current_->setText(QFontMetrics(current_->font())
                          .elidedText(file, Qt::ElideMiddle, std::max(200, current_->width())));
}

void SyncWindow::onFinished(const QString &port, const sync::SyncResult &result)
{
    if (port != port_)
        return;
    lastResult_ = result;
    if (closeAfterRun_) {
        closeAfterRun_ = false;
        close();
        return;
    }
    if (result.outcome == sync::SyncOutcome::Refused) {
        // The run did not start: nothing was written, the preview shows what it is now.
        if (result.reason == QLatin1String("plan-changed")) {
            showPlan(result.plan);
            changed_->setVisible(true);
        } else if (result.reason == QLatin1String("playlists-failed")) {
            showPlan(result.plan);
        } else if (result.reason == QLatin1String("library-unavailable")) {
            showLibraryNotReady(true);
        } else {
            page_ = Page::Comparing;
            refresh();
        }
        return;
    }
    showEnd(result);
}

void SyncWindow::showEnd(const sync::SyncResult &result)
{
    using sync::SyncOutcome;
    QString first;
    switch (result.outcome) {
    case SyncOutcome::Done:
        first = tr("The iPod is up to date.");
        break;
    case SyncOutcome::DoneWithErrors:
        first = tr("Some files could not be copied.");
        break;
    case SyncOutcome::Stopped:
        first = tr("The sync was stopped. The files already copied stay on the iPod.");
        break;
    case SyncOutcome::DeviceGone:
        first = tr("The iPod was unplugged during the sync. Plug it in again and press Sync: the "
                   "copy goes on where it stopped.");
        break;
    case SyncOutcome::Full:
        first = tr("The iPod is full.");
        break;
    case SyncOutcome::TooManyErrors:
        first = tr("The iPod stopped accepting files. Eject it, plug it in again, and try again.");
        break;
    case SyncOutcome::Refused:
        break;
    }
    endFirst_->setText(first);

    QStringList counts;
    if (result.converted > 0)
        counts << tr("%1 converted").arg(result.converted);
    if (result.copied > 0)
        counts << tr("%1 copied").arg(result.copied);
    if (result.replaced > 0)
        counts << tr("%1 replaced").arg(result.replaced);
    if (result.removed > 0)
        counts << tr("%1 removed").arg(result.removed);
    if (result.failed > 0)
        counts << tr("%1 failed").arg(result.failed);
    endCounts_->setText(counts.join(QStringLiteral(", ")));
    endCounts_->setVisible(!counts.isEmpty());

    endFailures_->clear();
    for (const sync::FailedFile &failure : result.failures) {
        QString step;
        if (failure.step == QLatin1String("convert"))
            step = tr("Could not convert the file") + QStringLiteral(" (") +
                   (failure.error == QLatin1String("Timed out") ? tr("Timed out") : failure.error) +
                   QLatin1Char(')');
        else if (failure.step == QLatin1String("read"))
            step = tr("Could not read the file");
        else if (failure.step == QLatin1String("write"))
            step = tr("Could not write to the iPod");
        else if (failure.step == QLatin1String("time"))
            step = tr("Could not set the date");
        else if (failure.step == QLatin1String("remove"))
            step = tr("Could not remove the old file");
        else if (failure.step == QLatin1String("rename"))
            step = tr("Could not rename the file");
        else
            step = tr("Size check failed");
        endFailures_->addItem(failure.path + QStringLiteral(": ") + step);
    }
    endFailures_->setVisible(endFailures_->count() > 0);
    // music-database.md section 11.5, with the reason in the details (the journal).
    endDatabase_->setText(tr("The music database could not be written. The iPod will show your "
                             "music in its file browser."));
    endDatabase_->setToolTip(result.database.reason);
    endDatabase_->setVisible(result.database.state == sync::DatabaseState::Failed);

    const SyncManager::VolumeSpace space = manager_.volumeSpace(port_);
    endSpace_->setVisible(space.total > 0);
    endSpace_->setText(
        tr("%1 used of %2, %3 free")
            .arg(sizeText(space.total - space.free), sizeText(space.total), sizeText(space.free)));

    showPage(Page::End);
    syncAgain_->setVisible(result.outcome != SyncOutcome::Done &&
                           result.outcome != SyncOutcome::DeviceGone);
    showEjectLine();
}

// Section 8: the result of the eject is said, good or not.
void SyncWindow::showEjectLine()
{
    if (page_ != Page::End)
        return;
    const SyncManager::EjectState state = manager_.ejectState(port_);
    using Status = SyncManager::EjectState::Status;
    QString text;
    if (state.status == Status::Running) {
        text = tr("Ejecting");
    } else if (state.status == Status::Done) {
        text = tr("You can unplug the iPod now.");
    } else if (state.status == Status::Failed) {
        text = tr("The iPod could not be ejected.");
        if (!state.message.isEmpty())
            text += QLatin1Char('\n') + state.message;
    } else if (lastResult_.outcome == sync::SyncOutcome::Done && !manager_.ejectAvailable()) {
        text = tr("Eject the iPod from the system before you unplug it.");
    }
    endEject_->setText(text);
    endEject_->setVisible(!text.isEmpty());
    ejectButton_->setVisible(manager_.ejectAvailable() && manager_.ipodPresent(port_) &&
                             state.status != Status::Done && state.status != Status::Running);
    ejectButton_->setEnabled(true);
}

void SyncWindow::onEject(const QString &port)
{
    if (port != port_)
        return;
    if (page_ == Page::Preview) {
        // The Eject of the page "up to date" (section 9.2): off while it runs, gone once done,
        // so that an iPod on its way out is not ejected twice. A failure lets it be tried again.
        using Status = SyncManager::EjectState::Status;
        const Status status = manager_.ejectState(port_).status;
        ejectButton_->setEnabled(status != Status::Running);
        if (status == Status::Done)
            ejectButton_->setVisible(false);
        return;
    }
    showEjectLine();
}

void SyncWindow::onIpodGone(const QString &port)
{
    if (port != port_)
        return;
    if (page_ == Page::End) {
        showEjectLine();
        return;
    }
    if (page_ == Page::Running)
        return; // the run ends `device-gone` by itself
    ++generation_;
    showPage(Page::Unplugged);
}

void SyncWindow::closeEvent(QCloseEvent *event)
{
    if (manager_.running() && manager_.runningPort() == port_) {
        bool stop = false;
        if (stopAsker_) {
            stop = stopAsker_();
        } else {
            QMessageBox box(QMessageBox::Question, QString(),
                            tr("Stop the sync? The files already copied stay on the iPod."),
                            QMessageBox::NoButton, this);
            QPushButton *stopButton = box.addButton(tr("Stop"), QMessageBox::AcceptRole);
            QPushButton *goOn = box.addButton(tr("Go on"), QMessageBox::RejectRole);
            box.setDefaultButton(goOn);
            box.exec();
            stop = box.clickedButton() == stopButton;
        }
        event->ignore();
        if (stop) {
            closeAfterRun_ = true;
            manager_.stopRun();
        }
        return;
    }
    ++generation_;
    QWidget::closeEvent(event);
    emit closed(key_);
}

} // namespace tacetos
