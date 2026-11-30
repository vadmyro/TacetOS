// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "tageditor.h"

#include "librarycontroller.h"
#include "librarypage.h"
#include "rules.h"
#include "rulesjobs.h"
#include "sortlayout.h"
#include "thumbnails.h"
#include "walk.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

constexpr int kEditorWidth = 560;

enum class Kind { Never, Unchanged, Moves, Sorted, NoPlace };

struct Destination
{
    Kind kind = Kind::Never;
    QString folder; // with a last `/`, for `Moves` and `Sorted`
    QString reason; // for `NoPlace`, as a sentence
};

TrackInfo edited(TrackInfo info, const TagChanges &changes)
{
    if (changes.title)
        info.title = *changes.title;
    if (changes.artist)
        info.artist = *changes.artist;
    if (changes.albumArtist)
        info.albumArtist = *changes.albumArtist;
    if (changes.album)
        info.album = *changes.album;
    if (changes.track)
        info.track = *changes.track;
    if (changes.disc)
        info.disc = *changes.disc;
    return info;
}

std::optional<Place> placeIn(const QStringList &parts, int first, const LibrarySettings &settings)
{
    if (parts.size() < first + 3)
        return std::nullopt;
    if (!settings.genres.contains(parts.at(first)) ||
        !settings.languages.contains(parts.at(first + 1)))
        return std::nullopt;
    return Place{parts.at(first), parts.at(first + 1)};
}

QString reasonText(LookupStatus status, const QString &artist)
{
    if (status == LookupStatus::NotInTable)
        return ltr("%1 is not in the artist table.").arg(artist);
    if (status == LookupStatus::InvalidPlace)
        return ltr("The artist table names a place that is not in your lists.");
    return ltr("No artist tag.");
}

// Sections 7.2 and 9: what the rules say of this track once `changes` are written.
Destination destinationOf(const CachedTrack &track, const TagChanges &changes,
                          const LibrarySettings &settings, const ArtistTable &table)
{
    Destination result;
    const bool inbox = track.area == areaName(Area::Inbox);
    const bool music = track.area == areaName(Area::Music);
    const bool book =
        track.area == areaName(Area::Audiobooks) && track.format == QLatin1String("m4b");
    if (track.info.status != ReadStatus::Ok || !(inbox || music || book))
        return result;

    const TrackInfo info = edited(track.info, changes);
    const QStringList parts = track.path.split(QLatin1Char('/'));
    const QString sorting = sortingArtist(info.albumArtist, info.artist);
    QString base;
    const ArtistTable *naming = &table;
    if (book || (inbox && track.format == QLatin1String("m4b"))) {
        base = areaFolder(Area::Audiobooks);
        naming = nullptr;
    } else {
        std::optional<Place> place;
        LookupResult found;
        if (inbox)
            place = placeIn(parts, 1, settings);
        if (!place) {
            found = table.lookup(sorting, settings.genres, settings.languages);
            if (found.status == LookupStatus::Found)
                place = found.place;
            else if (music && parts.at(0) == areaFolder(Area::Music))
                place = placeIn(parts, 1, settings);
        }
        if (!place) {
            if (inbox) {
                result.kind = Kind::NoPlace;
                result.reason = reasonText(found.status, sorting);
            } else {
                result.kind = Kind::Unchanged;
            }
            return result;
        }
        base = joinPath({areaFolder(Area::Music), place->genre, place->language});
    }
    const QString folder = joinPath(
        {base, artistFolder(info.albumArtist, info.artist, naming), albumFolder(info.album)});
    const QString name = trackFileName(info.title, info.track, info.disc, parts.last());
    result.folder = folder + QLatin1Char('/');
    if (inbox) {
        result.kind = Kind::Sorted;
    } else {
        const QString path = joinPath({folder, name});
        result.kind =
            path.toCaseFolded() == track.path.toCaseFolded() ? Kind::Unchanged : Kind::Moves;
    }
    return result;
}

bool changesPath(const TagChanges &changes)
{
    return changes.title || changes.artist || changes.albumArtist || changes.album ||
           changes.track || changes.disc;
}

QString fieldLabel(int field)
{
    switch (field) {
    case TagEditor::Title:
        return ltr("Title");
    case TagEditor::Artist:
        return ltr("Artist");
    case TagEditor::AlbumArtist:
        return ltr("Album artist");
    case TagEditor::Album:
        return ltr("Album");
    case TagEditor::Track:
        return ltr("Track");
    default:
        return ltr("Disc");
    }
}

void setField(TagChanges &changes, int field, const QString &value)
{
    switch (field) {
    case TagEditor::Title:
        changes.title = value;
        break;
    case TagEditor::Artist:
        changes.artist = value;
        break;
    case TagEditor::AlbumArtist:
        changes.albumArtist = value;
        break;
    case TagEditor::Album:
        changes.album = value;
        break;
    case TagEditor::Track:
        changes.track = value;
        break;
    default:
        changes.disc = value;
        break;
    }
}

QString fieldOf(const TrackInfo &info, int field)
{
    switch (field) {
    case TagEditor::Title:
        return info.title;
    case TagEditor::Artist:
        return info.artist;
    case TagEditor::AlbumArtist:
        return info.albumArtist;
    case TagEditor::Album:
        return info.album;
    case TagEditor::Track:
        return info.track;
    default:
        return info.disc;
    }
}

bool hasCategory(const QStringList &list, const QString &name)
{
    for (const QString &own : list) {
        if (own.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

} // namespace

QString placementLine(const QList<CachedTrack> &tracks, const TagChanges &changes,
                      const LibrarySettings &settings, const ArtistTable &table)
{
    QStringList moveFolders;
    QStringList sortFolders;
    QStringList reasons;
    int moves = 0;
    int unchanged = 0;
    int sorted = 0;
    for (const CachedTrack &track : tracks) {
        const Destination where = destinationOf(track, changes, settings, table);
        switch (where.kind) {
        case Kind::Moves:
            ++moves;
            if (!moveFolders.contains(where.folder))
                moveFolders.append(where.folder);
            break;
        case Kind::Unchanged:
            ++unchanged;
            break;
        case Kind::Sorted:
            ++sorted;
            if (!sortFolders.contains(where.folder))
                sortFolders.append(where.folder);
            break;
        case Kind::NoPlace:
            if (!reasons.contains(where.reason))
                reasons.append(where.reason);
            break;
        case Kind::Never:
            break;
        }
    }
    QStringList lines;
    if (moves > 0) {
        if (moveFolders.size() == 1 && unchanged == 0)
            lines << ltr("Moves to %1").arg(moveFolders.first());
        else
            lines << ltr("%1 tracks move, %2 stay where they are").arg(moves).arg(unchanged);
    }
    if (sorted > 0) {
        if (sortFolders.size() == 1)
            lines << ltr("Will be sorted to %1").arg(sortFolders.first());
        else
            lines << ltr("%1 tracks will be sorted").arg(sorted);
    }
    if (!reasons.isEmpty())
        lines << ltr("Stays in To Add: %1").arg(reasons.join(QStringLiteral(", ")));
    return lines.join(QLatin1Char('\n'));
}

QString categoryProblemText(const SettingsProblem &problem)
{
    if (problem.reason == QLatin1String("duplicate"))
        return ltr("This name is already in the list.");
    if (problem.reason == QLatin1String("empty"))
        return ltr("The name is empty.");
    if (problem.reason == QLatin1String("too-long"))
        return ltr("This name is too long.");
    if (problem.reason == QLatin1String("bad-edge"))
        return ltr("A name cannot start or end with a space or a dot.");
    return ltr("This name has a character that cannot be used.");
}

// ---------------------------------------------------------------------------------------------
// TagSaver

TagSaver::TagSaver(LibraryController *controller, QObject *parent)
    : QObject(parent), controller_(controller)
{
}

void TagSaver::sayFailure(const QString &path, const QString &text)
{
    failures_.append(QStringLiteral("%1: %2").arg(path, text));
}

void TagSaver::start(const QList<Edit> &edits, const QStringList &newCategories)
{
    if (running_)
        return;
    LibraryWorker *worker = controller_->worker();
    running_ = true;
    edits_ = edits;
    results_.clear();
    writeJobs_.clear();
    finalJobs_.clear();
    categoryJobs_.clear();
    categoryRefusal_.clear();
    failures_.clear();
    writesDone_ = 0;
    writesTotal_ = 0;
    placing_ = PlacingReport();
    sort_ = SortReport();
    if (!worker) {
        for (const Edit &edit : edits_)
            sayFailure(edit.track.path, ltr("The music folder is gone."));
        finishAll();
        return;
    }
    connections_[0] = connect(worker, &LibraryWorker::tagsWritten, this,
                              [this](const QString &absolutePath, const WriteResult &result) {
                                  results_.insert(absolutePath, result);
                              });
    connections_[1] = connect(worker, &LibraryWorker::jobFinished, this, &TagSaver::onJobFinished);
    connections_[2] = connect(worker, &LibraryWorker::placingFinished, this,
                              [this](const PlacingReport &report) { placing_ = report; });
    connections_[3] = connect(worker, &LibraryWorker::sortFinished, this,
                              [this](const SortReport &report) { sort_ = report; });
    connections_[4] = connect(
        worker, &LibraryWorker::rulesChangeFinished, this, [this](const RulesReport &report) {
            if (report.kind == RulesKind::AddCategory && !report.refusal.isEmpty())
                categoryRefusal_ =
                    report.refusal == QLatin1String("settings")
                        ? ltr("Library.json cannot be used: %1.").arg(report.problem)
                        : ltr("The file could not be written: %1.").arg(report.refusal);
        });

    // Section 7.3 step 1: the settings first, so a tag never names a category they lack.
    for (const QString &name : newCategories) {
        RulesChange change;
        change.kind = RulesKind::AddCategory;
        change.name = name;
        categoryJobs_.insert(worker->requestRulesChange(change));
    }
    if (categoryJobs_.isEmpty())
        startWrites();
}

void TagSaver::startWrites()
{
    LibraryWorker *worker = controller_->worker();
    for (const Edit &edit : std::as_const(edits_)) {
        if (edit.changes.isEmpty() && !edit.changes.grouping)
            continue;
        const QString absolute = QDir(controller_->folder()).filePath(edit.track.path);
        ++writesTotal_;
        writeJobs_.insert(worker->requestTagWrite(absolute, edit.changes), absolute);
    }
    if (writesTotal_ == 0) {
        finishWrites();
        return;
    }
    if (writesTotal_ > 1)
        controller_->showJob(ltr("Writing tags"), 0, writesTotal_);
}

void TagSaver::onJobFinished(quint64 id, bool ran)
{
    if (categoryJobs_.contains(id)) {
        categoryJobs_.remove(id);
        if (!ran && categoryRefusal_.isEmpty())
            categoryRefusal_ = ltr("The music folder is gone.");
        if (!categoryJobs_.isEmpty())
            return;
        if (!categoryRefusal_.isEmpty()) {
            for (const Edit &edit : std::as_const(edits_))
                sayFailure(edit.track.path, categoryRefusal_);
            finishAll();
            return;
        }
        startWrites();
        return;
    }
    const auto write = writeJobs_.find(id);
    if (write != writeJobs_.end()) {
        const QString absolute = write.value();
        writeJobs_.erase(write);
        ++writesDone_;
        if (!ran) {
            WriteResult gone;
            gone.outcome = WriteOutcome::SaveFailed;
            gone.error = ltr("The music folder is gone.");
            results_.insert(absolute, gone);
        }
        if (writesTotal_ > 1)
            controller_->showJob(ltr("Writing tags"), writesDone_, writesTotal_);
        if (writeJobs_.isEmpty())
            finishWrites();
        return;
    }
    if (finalJobs_.contains(id)) {
        finalJobs_.remove(id);
        if (finalJobs_.isEmpty())
            finishAll();
    }
}

// Section 7.3 step 3: the tracks written without error are placed again or sorted.
void TagSaver::finishWrites()
{
    controller_->clearJob();
    QStringList place;
    QStringList sort;
    for (const Edit &edit : std::as_const(edits_)) {
        if (edit.changes.isEmpty() && !edit.changes.grouping)
            continue;
        const QString absolute = QDir(controller_->folder()).filePath(edit.track.path);
        const WriteResult result = results_.value(absolute);
        if (!result.ok()) {
            sayFailure(edit.track.path, writeRefusalText(result));
            continue;
        }
        const CachedTrack &track = edit.track;
        if (track.area == areaName(Area::Inbox))
            sort.append(track.path);
        else if (changesPath(edit.changes) && (track.area == areaName(Area::Music) ||
                                               (track.area == areaName(Area::Audiobooks) &&
                                                track.format == QLatin1String("m4b"))))
            place.append(track.path);
    }
    LibraryWorker *worker = controller_->worker();
    placingAsked_ = !place.isEmpty();
    sortAsked_ = !sort.isEmpty();
    if (placingAsked_)
        finalJobs_.insert(worker->requestPlacing(place), 1);
    if (sortAsked_)
        finalJobs_.insert(worker->requestSort(sort), 2);
    placePaths_ = place;
    sortPaths_ = sort;
    if (finalJobs_.isEmpty())
        finishAll();
}

void TagSaver::finishAll()
{
    for (const QMetaObject::Connection &connection : connections_)
        disconnect(connection);
    controller_->clearJob();
    const auto refusalText = [](const QString &refusal, const QString &problem) {
        if (refusal == QLatin1String("settings"))
            return ltr("Library.json cannot be used: %1.").arg(problem);
        if (refusal == QLatin1String("root-missing"))
            return ltr("The music folder is gone.");
        return ltr("The folders of the library could not be made.");
    };
    if (placingAsked_) {
        if (placing_.refused()) {
            for (const QString &path : std::as_const(placePaths_))
                sayFailure(path, refusalText(placing_.refusal, placing_.problem));
        }
        for (const SortDuplicate &taken : std::as_const(placing_.duplicates))
            sayFailure(taken.path, ltr("Already in the library: %1").arg(taken.existing));
        for (const QString &path : std::as_const(placing_.failedFiles))
            sayFailure(path, ltr("The file could not be moved."));
    }
    if (sortAsked_) {
        if (sort_.refused()) {
            for (const QString &path : std::as_const(sortPaths_))
                sayFailure(path, refusalText(sort_.refusal, sort_.problem));
        }
        for (const SortDuplicate &taken : std::as_const(sort_.duplicateFiles))
            sayFailure(taken.path, ltr("Already in the library: %1").arg(taken.existing));
        for (const QString &path : std::as_const(sort_.failedFiles))
            sayFailure(path, ltr("The file could not be moved."));
    }
    placingAsked_ = false;
    sortAsked_ = false;
    running_ = false;
    if (!failures_.isEmpty()) {
        const QString text = ltr("%1 tracks could not be changed.").arg(failures_.size()) +
                             QLatin1Char('\n') + failures_.join(QLatin1Char('\n'));
        if (failureReporter_)
            failureReporter_(text);
        else
            QMessageBox::warning(nullptr, QString(), text);
    }
    emit finished();
}

// ---------------------------------------------------------------------------------------------
// CategoryBox

void CategoryBox::nextCheckState()
{
    setCheckState(checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
}

// ---------------------------------------------------------------------------------------------
// TagEditor

TagEditor::TagEditor(LibraryController *controller, ThumbnailCache *thumbnails,
                     const QList<CachedTrack> &tracks, QWidget *parent)
    : QDialog(parent), controller_(controller), thumbnails_(thumbnails), all_(tracks)
{
    setModal(true);
    setFixedWidth(kEditorWidth);
    const LibrarySettings::LoadResult loaded = LibrarySettings::load(controller_->folder());
    settings_ = loaded.settings;
    settingsBroken_ = loaded.status == LibrarySettings::Status::Broken;
    table_ = ArtistTable::load(controller_->folder());
    for (const CachedTrack &track : all_) {
        if (isWritableFormat(track.format))
            writable_.append(track);
        else if (!readOnlyFormats_.contains(track.format.toUpper()))
            readOnlyFormats_.append(track.format.toUpper());
    }
    build();
    fillFields();
    fillCategories();
    refresh();
}

void TagEditor::setFailureReporter(TagSaver::FailureReporter reporter)
{
    failureReporter_ = std::move(reporter);
}

void TagEditor::build()
{
    setWindowTitle(all_.size() == 1
                       ? ltr("Edit tags: %1").arg(QFileInfo(all_.first().path).completeBaseName())
                       : ltr("Edit tags: %1 tracks").arg(all_.size()));
    auto *outer = new QVBoxLayout(this);
    auto *title = new QLabel(windowTitle(), this);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    outer->addWidget(title);

    auto *body = new QHBoxLayout;
    cover_ = new CoverView(thumbnails_, this);
    if (!all_.isEmpty())
        cover_->setTrack(QDir(controller_->folder()).filePath(all_.first().path),
                         all_.first().info.art);
    body->addWidget(cover_, 0, Qt::AlignTop);

    auto *grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    for (int field = 0; field < FieldCount; ++field) {
        edits_[field] = new QLineEdit(this);
        edits_[field]->setToolTip(ltr("Leave it empty to remove this tag"));
        edits_[field]->setProperty("invalid", false);
        messages_[field] = new QLabel(this);
        messages_[field]->setProperty("role", QStringLiteral("danger"));
        messages_[field]->hide();
        grid->addWidget(new QLabel(fieldLabel(field), this), field * 2, 0);
        grid->addWidget(edits_[field], field * 2, 1);
        grid->addWidget(messages_[field], field * 2 + 1, 1);
        connect(edits_[field], &QLineEdit::textChanged, this, &TagEditor::refresh);
    }
    const int row = FieldCount * 2;
    grid->addWidget(new QLabel(ltr("Categories"), this), row, 0, Qt::AlignTop);
    categoryHost_ = new QWidget(this);
    new QGridLayout(categoryHost_);
    categoryHost_->layout()->setContentsMargins(0, 0, 0, 0);
    grid->addWidget(categoryHost_, row, 1);
    newButton_ = new QPushButton(ltr("+ New category"), this);
    newEdit_ = new QLineEdit(this);
    newEdit_->setProperty("invalid", false);
    newEdit_->hide();
    newMessage_ = new QLabel(this);
    newMessage_->setProperty("role", QStringLiteral("danger"));
    newMessage_->hide();
    grid->addWidget(newButton_, row + 1, 1, Qt::AlignLeft);
    grid->addWidget(newEdit_, row + 2, 1);
    grid->addWidget(newMessage_, row + 3, 1);
    body->addLayout(grid, 1);
    outer->addLayout(body);

    notice_ = new QLabel(this);
    notice_->setWordWrap(true);
    notice_->setProperty("role", QStringLiteral("secondary"));
    notice_->hide();
    placement_ = new QLabel(this);
    placement_->setWordWrap(true);
    placement_->setProperty("role", QStringLiteral("secondary"));
    outer->addWidget(notice_);
    outer->addWidget(placement_);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    cancel_ = new QPushButton(ltr("Cancel"), this);
    save_ = new QPushButton(ltr("Save"), this);
    save_->setProperty("role", QStringLiteral("primary"));
    save_->setDefault(true);
    buttons->addWidget(cancel_);
    buttons->addWidget(save_);
    outer->addLayout(buttons);

    connect(cancel_, &QPushButton::clicked, this, &QDialog::reject);
    connect(save_, &QPushButton::clicked, this, &TagEditor::save);
    connect(newButton_, &QPushButton::clicked, this, [this] {
        newEdit_->show();
        newEdit_->setFocus();
    });
    connect(newEdit_, &QLineEdit::textChanged, this, [this](const QString &text) {
        const QString message = text.isEmpty() ? QString() : checkNewName(text);
        newMessage_->setText(message);
        newMessage_->setVisible(!message.isEmpty());
        newEdit_->setProperty("invalid", !message.isEmpty());
        newEdit_->style()->unpolish(newEdit_);
        newEdit_->style()->polish(newEdit_);
        refresh();
    });
    connect(newEdit_, &QLineEdit::returnPressed, this, [this] { addNewCategory(); });
    connect(thumbnails_, &ThumbnailCache::thumbnailReady, this, [this] { update(); });
}

void TagEditor::fillFields()
{
    for (int field = 0; field < FieldCount; ++field) {
        QString common;
        bool same = true;
        for (int i = 0; i < writable_.size(); ++i) {
            const QString value = fieldOf(writable_.at(i).info, field);
            if (i == 0)
                common = value;
            else if (value != common)
                same = false;
        }
        originals_[field] = same ? common : QString();
        QSignalBlocker blocker(edits_[field]);
        edits_[field]->setText(originals_[field]);
        if (!same)
            edits_[field]->setPlaceholderText(ltr("Several values"));
        const bool several = writable_.size() > 1;
        edits_[field]->setEnabled(!writable_.isEmpty() &&
                                  !(several && (field == Title || field == Track)));
    }
    if (!readOnlyFormats_.isEmpty()) {
        const QString formats = readOnlyFormats_.join(QStringLiteral(", "));
        notice_->setText(
            all_.size() == 1
                ? ltr("TacetOS can read the tags of %1 files, but not write them.").arg(formats)
                : ltr("%1 of these tracks cannot be changed (%2 files).")
                      .arg(all_.size() - writable_.size())
                      .arg(formats));
        notice_->show();
    }
}

void TagEditor::fillCategories()
{
    QStringList unknown;
    for (const CachedTrack &track : writable_) {
        for (const QString &name : track.info.grouping) {
            if (!hasCategory(settings_.categories, name) && !hasCategory(unknown, name))
                unknown.append(name);
        }
    }
    const auto stateOf = [this](const QString &name) {
        int have = 0;
        for (const CachedTrack &track : std::as_const(writable_)) {
            if (hasCategory(track.info.grouping, name))
                ++have;
        }
        if (writable_.isEmpty() || have == 0)
            return Qt::Unchecked;
        return have == writable_.size() ? Qt::Checked : Qt::PartiallyChecked;
    };
    for (const QString &name : std::as_const(settings_.categories))
        addCategoryBox(name, stateOf(name), true);
    for (const QString &name : std::as_const(unknown))
        addCategoryBox(name, stateOf(name), false);
    if (settingsBroken_) {
        newButton_->setEnabled(false);
        newButton_->setToolTip(controller_->settingsProblem());
    }
    if (writable_.isEmpty())
        newButton_->setEnabled(false);
}

void TagEditor::addCategoryBox(const QString &name, Qt::CheckState state, bool known)
{
    auto *box = new CategoryBox(name, categoryHost_);
    if (state == Qt::PartiallyChecked)
        box->setTristate(true);
    box->setCheckState(state);
    box->setEnabled(!writable_.isEmpty());
    if (!known) {
        QFont italic = box->font();
        italic.setItalic(true);
        box->setFont(italic);
    }
    auto *layout = static_cast<QGridLayout *>(categoryHost_->layout());
    const int index = boxes_.size();
    layout->addWidget(box, index / 3, index % 3);
    boxes_.append(box);
    knownNames_.append(name);
    initial_.insert(name, state);
    connect(box, &QCheckBox::checkStateChanged, this, &TagEditor::refresh);
}

CategoryBox *TagEditor::categoryBox(const QString &name) const
{
    for (CategoryBox *box : boxes_) {
        if (box->text() == name)
            return box;
    }
    return nullptr;
}

QString TagEditor::checkNewName(const QString &name) const
{
    if (hasCategory(knownNames_, name))
        return ltr("This name is already in the list.");
    LibrarySettings next = settings_;
    next.categories.append(name);
    const std::optional<SettingsProblem> problem = LibrarySettings::validate(next);
    return problem ? categoryProblemText(*problem) : QString();
}

bool TagEditor::addNewCategory()
{
    const QString name = newEdit_->text();
    if (name.isEmpty() || !checkNewName(name).isEmpty() || settingsBroken_)
        return false;
    {
        QSignalBlocker blocker(newEdit_);
        newEdit_->clear();
    }
    newEdit_->hide();
    newMessage_->hide();
    addCategoryBox(name, Qt::Unchecked, true);
    added_.append(name);
    boxes_.last()->setCheckState(Qt::Checked);
    return true;
}

bool TagEditor::fieldChanged(Field field) const
{
    return edits_[field]->isEnabled() && edits_[field]->text() != originals_[field];
}

// Section 7.1: the rules of `library.md` section 5.1 for the formats of the tracks.
QString TagEditor::fieldProblem(Field field) const
{
    if (!fieldChanged(field))
        return QString();
    TagChanges one;
    setField(one, field, edits_[field]->text());
    for (const CachedTrack &track : writable_) {
        if (!firstInvalidField(one, track.format).isEmpty())
            return ltr("%1 is not valid.").arg(fieldLabel(field));
    }
    return QString();
}

TagChanges TagEditor::changes() const
{
    TagChanges result;
    for (int field = 0; field < FieldCount; ++field) {
        if (fieldChanged(Field(field)))
            setField(result, field, edits_[field]->text());
    }
    return result;
}

QList<TagSaver::Edit> TagEditor::edits() const
{
    QList<TagSaver::Edit> result;
    const TagChanges common = changes();
    for (const CachedTrack &track : writable_) {
        TagSaver::Edit edit;
        edit.track = track;
        edit.changes = common;
        QStringList list = track.info.grouping;
        for (CategoryBox *box : boxes_) {
            const QString name = box->text();
            const Qt::CheckState now = box->checkState();
            if (now == initial_.value(name, Qt::Unchecked) || now == Qt::PartiallyChecked)
                continue;
            if (now == Qt::Checked && !hasCategory(list, name)) {
                list.append(name);
            } else if (now == Qt::Unchecked) {
                list.erase(std::remove_if(list.begin(), list.end(),
                                          [&](const QString &own) {
                                              return own.compare(name, Qt::CaseInsensitive) == 0;
                                          }),
                           list.end());
            }
        }
        if (list != track.info.grouping)
            edit.changes.grouping = list;
        if (!edit.changes.isEmpty() || edit.changes.grouping)
            result.append(edit);
    }
    return result;
}

void TagEditor::refresh()
{
    if (!save_ || !placement_)
        return;
    bool valid = true;
    for (int field = 0; field < FieldCount; ++field) {
        const QString problem = fieldProblem(Field(field));
        messages_[field]->setText(problem);
        messages_[field]->setVisible(!problem.isEmpty());
        const bool invalid = !problem.isEmpty();
        if (edits_[field]->property("invalid").toBool() != invalid) {
            edits_[field]->setProperty("invalid", invalid);
            edits_[field]->style()->unpolish(edits_[field]);
            edits_[field]->style()->polish(edits_[field]);
        }
        if (invalid)
            valid = false;
    }
    const QString pending = newEdit_->text();
    if (!pending.isEmpty() && !checkNewName(pending).isEmpty())
        valid = false;
    const QList<TagSaver::Edit> list = edits();
    save_->setEnabled(valid && !list.isEmpty());
    // Categories never move a track (section 7.4): no line for them alone.
    const TagChanges fields = changes();
    placement_->setText(list.isEmpty() || !changesPath(fields)
                            ? QString()
                            : placementLine(writable_, fields, settings_, table_));
    placement_->setVisible(!placement_->text().isEmpty());
}

void TagEditor::save()
{
    if (!save_->isEnabled() || saved_)
        return;
    saved_ = true;
    QStringList categories;
    for (const QString &name : std::as_const(added_)) {
        if (categoryBox(name) && categoryBox(name)->checkState() != Qt::Unchecked)
            categories.append(name);
    }
    const QList<TagSaver::Edit> list = edits();
    // Section 7.3: the work goes on after the dialog is gone, so it belongs to the controller.
    auto *saver = new TagSaver(controller_, controller_);
    saver->setFailureReporter(failureReporter_);
    connect(saver, &TagSaver::finished, saver, &QObject::deleteLater);
    accept();
    saver->start(list, categories);
}

} // namespace tacetos
