// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "home/ipodcard.h"

#include "style/appfont.h"
#include "sync/syncoffer.h"

#include <QCoreApplication>
#include <QFile>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSvgRenderer>
#include <QVBoxLayout>
#include <algorithm>

namespace tacetos {

using namespace device;

namespace {

constexpr int kDrawingHeight = 112;

QString htr(const char *text)
{
    return QCoreApplication::translate("home", text);
}

// The detection state under a displayed state that has none of its own (`busy`,
// `done`, `failed`): what the card offers is what that state offers.
std::optional<IpodState> underlyingState(const ScreenEntry &entry)
{
    if (!entry.ipod)
        return std::nullopt;
    return entry.ipod->state;
}

struct Buttons
{
    bool eject = false;
    bool open = false;
    QString openText;
    HomeAction openAction = HomeAction::Open;
};

// Section 6.
Buttons buttonsFor(const ScreenEntry &entry, HostSystem host)
{
    Buttons buttons;
    std::optional<IpodState> detection;
    switch (entry.state.kind) {
    case ScreenKind::Ready:
        detection = IpodState::Ready;
        break;
    case ScreenKind::NotMounted:
        detection = IpodState::NoVolume;
        break;
    case ScreenKind::Attention:
        detection = entry.state.reason;
        break;
    case ScreenKind::Failed:
    case ScreenKind::Busy:
        // The buttons of the state underneath (a busy card shows them disabled, so
        // the card does not change shape).
        detection = underlyingState(entry);
        break;
    default:
        break;
    }
    if (!detection)
        return buttons;

    switch (*detection) {
    case IpodState::Ready:
        buttons.eject = buttons.open = true;
        buttons.openText = htr("Files");
        buttons.openAction = HomeAction::Files;
        break;
    case IpodState::NoVolume:
        if (host == HostSystem::Linux) {
            buttons.eject = buttons.open = true;
            buttons.openText = htr("Open");
            buttons.openAction = HomeAction::Mount;
        }
        break;
    case IpodState::MacFormat:
        buttons.eject = buttons.open = true;
        buttons.openText = htr("Open read only");
        buttons.openAction = HomeAction::MountReadOnly;
        break;
    default:
        break;
    }
    return buttons;
}

// The state that detection alone would show for `ipod`: the card of a `done` or a `failed`
// keeps saying that, under the banner.
ScreenState detectionScreen(const DetectedIpod &ipod)
{
    ScreenState state;
    switch (ipod.state) {
    case IpodState::Ready:
        state.kind = ScreenKind::Ready;
        break;
    case IpodState::NoVolume:
        state.kind = ScreenKind::NotMounted;
        break;
    case IpodState::Dfu:
        state.kind = ScreenKind::Dfu;
        break;
    case IpodState::Waiting:
        state.kind = ScreenKind::Reading;
        break;
    default:
        state.kind = ScreenKind::Attention;
        state.reason = ipod.state;
        break;
    }
    return state;
}

const char *dotRole(ScreenKind kind)
{
    switch (kind) {
    case ScreenKind::Ready:
    case ScreenKind::Done:
        return "dot-accent";
    case ScreenKind::Attention:
    case ScreenKind::Failed:
        return "dot-danger";
    default:
        return "dot-secondary";
    }
}

QString gigabytes(qint64 bytes)
{
    return QLocale().toString(static_cast<double>(bytes) / 1e9, 'f', 1);
}

// The name on top of the card: the name of detection (variant, else model), else "iPod".
QString nameOf(const std::optional<DetectedIpod> &ipod, const QList<Model> &models)
{
    const QString name = ipod ? ipodName(*ipod, models) : QString();
    return name.isEmpty() ? htr("iPod") : name;
}

// The drawing of a model that is known for sure, else the generic one.
QString drawingIdOf(const QString &model)
{
    if (!model.isEmpty() && QFile::exists(QStringLiteral(":/models/%1.svg").arg(model)))
        return model;
    return QStringLiteral("generic");
}

QString drawingIdOf(const std::optional<DetectedIpod> &ipod)
{
    return drawingIdOf(ipod ? ipod->model : QString());
}

} // namespace

IpodCard::IpodCard(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("ipodCard"));
    setProperty("role", QStringLiteral("card"));
    setAttribute(Qt::WA_StyledBackground);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(1, 1, 1, 1);
    outer->setSpacing(0);

    banner_ = new QFrame(this);
    banner_->setObjectName(QStringLiteral("banner"));
    banner_->setAttribute(Qt::WA_StyledBackground);
    auto *bannerLayout = new QHBoxLayout(banner_);
    bannerLayout->setContentsMargins(20, 10, 20, 10);
    bannerText_ = new QLabel(banner_);
    bannerText_->setObjectName(QStringLiteral("bannerText"));
    bannerText_->setWordWrap(true);
    bannerText_->setFont(fontFor(TextStyle::Body));
    bannerLayout->addWidget(bannerText_);
    banner_->hide();
    outer->addWidget(banner_);

    auto *content = new QVBoxLayout;
    content->setContentsMargins(19, 19, 19, 19);
    content->setSpacing(16);
    outer->addLayout(content);

    auto *top = new QHBoxLayout;
    top->setSpacing(20);
    content->addLayout(top);

    // The drawing, and under it the choice of its colour when the colour is not known.
    auto *drawingColumn = new QVBoxLayout;
    drawingColumn->setSpacing(8);
    top->addLayout(drawingColumn);
    drawing_ = new QLabel(this);
    drawing_->setObjectName(QStringLiteral("drawing"));
    drawingColumn->addWidget(drawing_, 0, Qt::AlignTop | Qt::AlignLeft);
    colourRow_ = new QWidget(this);
    colourRow_->setObjectName(QStringLiteral("colourRow"));
    colourGrid_ = new QGridLayout(colourRow_);
    colourGrid_->setContentsMargins(0, 0, 0, 0);
    colourGrid_->setSpacing(8);
    colourRow_->hide();
    drawingColumn->addWidget(colourRow_, 0, Qt::AlignTop | Qt::AlignLeft);
    drawingColumn->addStretch(1);
    top->setAlignment(drawingColumn, Qt::AlignTop);

    auto *text = new QVBoxLayout;
    text->setSpacing(4);
    top->addLayout(text, 1);

    nameLabel_ = new QLabel(this);
    nameLabel_->setObjectName(QStringLiteral("ipodName"));
    nameLabel_->setFont(fontFor(TextStyle::Title));
    nameLabel_->setWordWrap(true);
    text->addWidget(nameLabel_);

    auto *stateRow = new QHBoxLayout;
    stateRow->setSpacing(8);
    dot_ = new QFrame(this);
    dot_->setObjectName(QStringLiteral("stateDot"));
    dot_->setAttribute(Qt::WA_StyledBackground);
    dot_->setFixedSize(8, 8);
    // Level with the middle of the first line of text.
    auto *dotColumn = new QVBoxLayout;
    dotColumn->setContentsMargins(0, 7, 0, 0);
    dotColumn->addWidget(dot_, 0, Qt::AlignTop);
    stateRow->addLayout(dotColumn);
    state_ = new QLabel(this);
    state_->setObjectName(QStringLiteral("ipodState"));
    state_->setFont(fontFor(TextStyle::Body));
    state_->setWordWrap(true);
    stateRow->addWidget(state_, 1);
    text->addLayout(stateRow);

    firmware_ = new QLabel(this);
    firmware_->setObjectName(QStringLiteral("ipodFirmware"));
    firmware_->setProperty("role", QStringLiteral("secondary"));
    firmware_->setFont(fontFor(TextStyle::Secondary));
    text->addWidget(firmware_);

    update_ = new QLabel(this);
    update_->setObjectName(QStringLiteral("ipodUpdate"));
    update_->setProperty("role", QStringLiteral("accent"));
    update_->setFont(fontFor(TextStyle::Secondary));
    update_->hide();
    text->addWidget(update_);

    healthLine_ = new QLabel(this);
    healthLine_->setObjectName(QStringLiteral("ipodHealth"));
    healthLine_->setProperty("role", QStringLiteral("secondary"));
    healthLine_->setFont(fontFor(TextStyle::Secondary));
    healthLine_->setWordWrap(true);
    healthLine_->hide();
    text->addWidget(healthLine_);

    // Section 4, Details: the capacity and the serial number, which the user can copy.
    details_ = new QLabel(this);
    details_->setObjectName(QStringLiteral("ipodDetails"));
    details_->setProperty("role", QStringLiteral("secondary"));
    details_->setFont(fontFor(TextStyle::Secondary));
    details_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->addWidget(details_);

    spaceBar_ = new SpaceBar(this);
    meter_ = new SpaceMeter(this);
    connect(meter_, &SpaceMeter::finished, this, [this](const device::SpaceUsage &usage) {
        usage_ = usage;
        showSpace();
    });
    busyBar_ = new QProgressBar(this);
    busyBar_->setObjectName(QStringLiteral("busyBar"));
    busyBar_->setRange(0, 0);
    busyBar_->setTextVisible(false);
    busyBar_->setFixedHeight(6);
    spaceLabel_ = new QLabel(this);
    spaceLabel_->setObjectName(QStringLiteral("spaceLabel"));
    spaceLabel_->setProperty("role", QStringLiteral("secondary"));
    spaceLabel_->setFont(fontFor(TextStyle::Secondary));
    spaceLabel_->setWordWrap(true);
    text->addSpacing(8);
    text->addWidget(spaceBar_);
    text->addWidget(busyBar_);
    text->addSpacing(2);
    text->addWidget(spaceLabel_);

    // The legend: one entry per part, a dot of 8 px in the colour of the part, then the text.
    legendBox_ = new QWidget(this);
    legendBox_->setObjectName(QStringLiteral("spaceLegend"));
    auto *legendGrid = new QGridLayout(legendBox_);
    legendGrid->setContentsMargins(0, 0, 0, 0);
    legendGrid->setHorizontalSpacing(16);
    legendGrid->setVerticalSpacing(2);
    static const char *const kLegendNames[] = {"legendMusic", "legendPhotos", "legendOther",
                                               "legendFree"};
    static const char *const kLegendRoles[] = {"dot-accent", "dot-photos", "dot-other",
                                               "dot-track"};
    for (int i = 0; i < 4; ++i) {
        auto *entry = new QWidget(legendBox_);
        auto *row = new QHBoxLayout(entry);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        auto *dot = new QFrame(entry);
        dot->setAttribute(Qt::WA_StyledBackground);
        dot->setFixedSize(8, 8);
        dot->setProperty("role", QString::fromLatin1(kLegendRoles[i]));
        row->addWidget(dot, 0, Qt::AlignVCenter);
        auto *label = new QLabel(entry);
        label->setObjectName(QString::fromLatin1(kLegendNames[i]));
        label->setProperty("role", QStringLiteral("secondary"));
        label->setFont(fontFor(TextStyle::Secondary));
        row->addWidget(label);
        row->addStretch(1);
        legendGrid->addWidget(entry, i / 2, i % 2);
        legend_.append(label);
        legendEntries_.append(entry);
    }
    legendGrid->setColumnStretch(0, 1);
    legendGrid->setColumnStretch(1, 1);
    text->addWidget(legendBox_);
    text->addStretch(1);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    eject_ = new QPushButton(htr("Eject"), this);
    eject_->setObjectName(QStringLiteral("ejectButton"));
    eject_->setProperty("role", QStringLiteral("secondary"));
    eject_->setFont(fontFor(TextStyle::Button));
    eject_->setFocusPolicy(Qt::StrongFocus);
    bootLogo_ = new QPushButton(htr("Boot logo"), this);
    bootLogo_->setObjectName(QStringLiteral("bootLogoButton"));
    bootLogo_->setProperty("role", QStringLiteral("secondary"));
    bootLogo_->setFont(fontFor(TextStyle::Button));
    bootLogo_->setFocusPolicy(Qt::StrongFocus);
    bootLogo_->hide();
    open_ = new QPushButton(htr("Open"), this);
    open_->setObjectName(QStringLiteral("openButton"));
    open_->setProperty("role", QStringLiteral("primary"));
    open_->setFont(fontFor(TextStyle::Button));
    open_->setFocusPolicy(Qt::StrongFocus);
    // `ipod-files.md` section 2: what Show files did, in a small menu after Eject.
    more_ = new QPushButton(QCoreApplication::translate("files", "More"), this);
    more_->setObjectName(QStringLiteral("moreButton"));
    more_->setProperty("role", QStringLiteral("secondary"));
    more_->setFont(fontFor(TextStyle::Button));
    more_->setFocusPolicy(Qt::StrongFocus);
    auto *menu = new QMenu(more_);
    menu->addAction(QCoreApplication::translate("files", "Show in your file manager"), this,
                    [this] { emit actionRequested(HomeAction::Open); });
    more_->setMenu(menu);
    more_->hide();
    // Health section 9: always secondary, right before Files.
    health_ = new QPushButton(htr("Health"), this);
    health_->setObjectName(QStringLiteral("healthButton"));
    health_->setProperty("role", QStringLiteral("secondary"));
    health_->setFont(fontFor(TextStyle::Button));
    health_->setFocusPolicy(Qt::StrongFocus);
    health_->hide();
    uninstall_ = new QPushButton(htr("Uninstall"), this);
    uninstall_->setObjectName(QStringLiteral("uninstallButton"));
    uninstall_->setProperty("role", QStringLiteral("secondary"));
    uninstall_->setFont(fontFor(TextStyle::Button));
    uninstall_->hide();
    sync_ = new QPushButton(htr("Sync"), this);
    sync_->setObjectName(QStringLiteral("syncButton"));
    sync_->setProperty("role", QStringLiteral("primary"));
    sync_->setFont(fontFor(TextStyle::Button));
    sync_->hide();
    wizard_ = new QPushButton(htr("Install TacetOS"), this);
    wizard_->setObjectName(QStringLiteral("wizardButton"));
    wizard_->setProperty("role", QStringLiteral("primary"));
    wizard_->setFont(fontFor(TextStyle::Button));
    wizard_->hide();
    // Section 6, the order of every button (D80): Eject, More, Health, Files, Uninstall, Sync,
    // then Install, Update or Resume. The boot logo button comes before Files.
    buttons->addWidget(eject_);
    buttons->addWidget(more_);
    buttons->addWidget(health_);
    buttons->addWidget(bootLogo_);
    buttons->addWidget(open_);
    buttons->addWidget(uninstall_);
    buttons->addWidget(sync_);
    buttons->addWidget(wizard_);
    content->addLayout(buttons);

    connect(eject_, &QPushButton::clicked, this,
            [this] { emit actionRequested(HomeAction::Eject); });
    connect(uninstall_, &QPushButton::clicked, this,
            [this] { emit actionRequested(HomeAction::UninstallWizard); });
    connect(wizard_, &QPushButton::clicked, this, [this] { emit actionRequested(wizardAction_); });
    connect(sync_, &QPushButton::clicked, this, [this] {
        emit actionRequested(syncWindowOpen_ ? HomeAction::ShowSync : HomeAction::Sync);
    });
    connect(open_, &QPushButton::clicked, this, [this] { emit actionRequested(openAction_); });
    connect(bootLogo_, &QPushButton::clicked, this,
            [this] { emit actionRequested(HomeAction::BootLogo); });
    connect(health_, &QPushButton::clicked, this,
            [this] { emit actionRequested(HomeAction::Health); });

    setEntry(ScreenEntry(), {});
}

void IpodCard::setEntry(const ScreenEntry &entry, const QList<Model> &models, HostSystem host)
{
    portPath_ = entry.portPath;
    name_ = nameOf(entry.ipod, models);
    nameLabel_->setText(name_);

    const ScreenKind kind = entry.state.kind;

    // The state line. After `done` and `failed` the banner says the news and the line keeps
    // saying what the iPod is.
    QString message;
    if (kind == ScreenKind::Done || kind == ScreenKind::Failed) {
        if (entry.ipod) {
            const ScreenState detected = detectionScreen(*entry.ipod);
            message = detected.kind == ScreenKind::Ready
                          ? htr("Ready.")
                          : screenMessage(detected, entry.ipod, models, host);
        }
    } else if (kind == ScreenKind::Ready) {
        // The name is above and the format tells the user nothing.
        message = htr("Ready.");
    } else {
        message = screenMessage(entry.state, entry.ipod, models, host);
    }
    state_->setText(message);
    state_->setVisible(!message.isEmpty());
    setRole(state_, kind == ScreenKind::Attention ? "danger" : "");
    setRole(dot_, dotRole(kind));

    // No firmware line once the iPod is released: it cannot be read any more.
    const QString firmware =
        entry.ipod && kind != ScreenKind::Released ? firmwareMessage(*entry.ipod) : QString();
    firmware_->setText(firmware);
    firmware_->setVisible(!firmware.isEmpty());

    // Section 4: the space, only for a mounted volume of known size.
    const bool busy = kind == ScreenKind::Busy;
    const bool offline = kind == ScreenKind::Released || kind == ScreenKind::Rebooting ||
                         kind == ScreenKind::Unplugged;
    const VolumeInfo *volume = entry.ipod && entry.ipod->volume ? &*entry.ipod->volume : nullptr;
    const bool spaceKnown =
        !offline && volume && !volume->mountPoint.isEmpty() && volume->totalBytes > 0;
    // Details line (section 4, item 4): capacity when the volume is known, and the serial.
    {
        const bool capacity = spaceKnown;
        const QString serialText = entry.ipod && !entry.ipod->serial.isEmpty()
                                       ? htr("serial %1").arg(entry.ipod->serial)
                                       : QString();
        const QString capacityText =
            capacity ? htr("%1 GB").arg(gigabytes(volume->totalBytes)) : QString();
        QString details;
        if (capacity && !serialText.isEmpty())
            details = htr("%1, serial %2").arg(capacityText, entry.ipod->serial);
        else
            details = capacity ? capacityText : serialText;
        details_->setText(details);
        details_->setVisible(!details.isEmpty());
    }
    // The space by type (section 4.3): walked in the background when the card reaches `ready`.
    const QString mountPoint = spaceKnown ? volume->mountPoint : QString();
    if (mountPoint != mountPoint_ || !spaceKnown) {
        meter_->cancel();
        usage_.reset();
        walkedReady_ = false;
    }
    mountPoint_ = mountPoint;
    spaceKnown_ = spaceKnown;
    total_ = spaceKnown ? volume->totalBytes : 0;
    free_ = spaceKnown ? std::clamp<qint64>(volume->freeBytes, 0, total_) : 0;
    firmwareFolders_ = firmwareFolders(models);
    if (spaceKnown) {
        if (usage_ && usage_->total != total_)
            usage_.reset();
        if (kind == ScreenKind::Ready && !walkedReady_)
            startWalk();
        walkedReady_ = kind == ScreenKind::Ready;
    }
    spaceBar_->setVisible(spaceKnown && !busy);
    busyBar_->setVisible(busy);
    spaceLabel_->setVisible(spaceKnown);
    legendBox_->setVisible(spaceKnown && !busy);
    showSpace();

    // The banner (section 4.1).
    const bool banner = kind == ScreenKind::Done || kind == ScreenKind::Failed;
    if (banner) {
        bannerText_->setText(screenMessage(entry.state, entry.ipod, models, host));
        const bool failed = kind == ScreenKind::Failed;
        setRole(banner_, failed ? "banner-failed" : "banner-done");
        setRole(bannerText_, failed ? "danger" : "");
    }
    banner_->setVisible(banner);

    // The buttons (section 6).
    const Buttons buttons = buttonsFor(entry, host);
    openAction_ = buttons.openAction;
    ejectShown_ = buttons.eject;
    openShown_ = buttons.open;
    eject_->setVisible(ejectShown_);
    open_->setVisible(openShown_);
    more_->setVisible(openShown_ && openAction_ == HomeAction::Files);
    more_->setEnabled(!busy);
    open_->setText(buttons.openText.isEmpty() ? htr("Open") : buttons.openText);
    eject_->setEnabled(!busy);
    open_->setEnabled(!busy);
    health_->setEnabled(!busy);
    wizardShown_ = !busy &&
                   (kind == ScreenKind::Ready || kind == ScreenKind::NotMounted ||
                    kind == ScreenKind::Attention) &&
                   entry.ipod.has_value();
    updatable_ = false;
    healthAllowed_ = false;
    busy_ = busy;
    {
        // A busy card keeps its Sync button, off (section 10): the state underneath decides.
        ScreenEntry underneath = entry;
        if (busy)
            underneath.state.kind = ScreenKind::Ready;
        syncAllowed_ = syncOffered(underneath, false);
    }
    if (entry.ipod) {
        const FirmwareKind line = entry.ipod->firmwareLine.kind;
        firmwareIsOurs_ = line == FirmwareKind::Tacetos || line == FirmwareKind::Custom;
        updatable_ = kind == ScreenKind::Ready && line == FirmwareKind::Tacetos;
        healthAllowed_ = line == FirmwareKind::Tacetos && buttons.openAction == HomeAction::Files &&
                         (kind == ScreenKind::Ready || kind == ScreenKind::Busy);
        isClassic_ = false;
        for (const Model &m : models)
            if (m.id == entry.ipod->model && m.family == QLatin1String("classic"))
                isClassic_ = true;
    }
    // Boot screen section 8.1: a firmware that can show the logo, on a model of one known screen.
    bootLogoShown_ = false;
    if (kind == ScreenKind::Ready && entry.ipod && firmwareIsOurs_)
        for (const Model &m : models)
            if (m.id == entry.ipod->model && m.screen)
                bootLogoShown_ = true;
    updateWizardButtons();
    updateButtonNames();

    setAccessibleName(message.isEmpty() ? name_ : QStringLiteral("%1, %2").arg(name_, message));

    drawingId_ = drawingIdOf(entry.ipod);
    drawing_->setProperty("drawingId", drawingId_);
    models_ = models;
    // Section 4.2: the generic drawing is never recoloured and has no choice.
    const QString modelId = drawingId_ == QLatin1String("generic") ? QString() : drawingId_;
    const QString serial = entry.ipod ? entry.ipod->serial : QString();
    if (modelId != modelId_ || serial != serial_) {
        // Another iPod on this card: a choice that was only in memory goes away.
        choice_.clear();
        modelId_ = modelId;
        serial_ = serial;
    }
    if (!serial_.isEmpty()) {
        QSettings settings;
        choice_ = savedColourChoice(settings, serial_);
    }
    applyColour();
}

// Section 4.3: the bar, the label and the legend. Two parts while the walk runs (and no result
// is kept), four parts when it ended.
void IpodCard::showSpace()
{
    if (!spaceKnown_)
        return;
    const qint64 used = total_ - free_;
    spaceLabel_->setText(htr("%1 GB used of %2 GB").arg(gigabytes(used), gigabytes(total_)));
    if (usage_) {
        spaceBar_->setUsage(*usage_);
        legend_.at(0)->setText(htr("Music %1 GB").arg(gigabytes(usage_->music)));
        legend_.at(1)->setText(htr("Photos %1 GB").arg(gigabytes(usage_->photos)));
        legend_.at(2)->setText(htr("Other %1 GB").arg(gigabytes(usage_->other)));
        legend_.at(3)->setText(htr("Free %1 GB").arg(gigabytes(usage_->free)));
    } else {
        spaceBar_->setSimple(used, total_);
        legend_.at(0)->setText(htr("Used %1 GB").arg(gigabytes(used)));
        legend_.at(3)->setText(htr("Free %1 GB").arg(gigabytes(free_)));
    }
    legendEntries_.at(1)->setVisible(usage_.has_value());
    legendEntries_.at(2)->setVisible(usage_.has_value());
}

void IpodCard::startWalk()
{
    if (!spaceKnown_ || mountPoint_.isEmpty())
        return;
    meter_->start(mountPoint_, total_, free_, firmwareFolders_);
}

void IpodCard::refreshSpace()
{
    if (!spaceKnown_)
        return;
    startWalk();
    showSpace();
}

void IpodCard::applyColour()
{
    colour_ = tacetos::drawingColour(models_, modelId_, serial_, choice_);
    drawing_->setProperty("colourKey", colour_.colour.key);
    buildColourDots();
    for (ColourDot *dot : std::as_const(dots_))
        dot->setCurrent(colour_.source == ColourSource::Choice &&
                        dot->colourKey() == colour_.colour.key);
    colourRow_->setVisible(colour_.showChoices());
    drawModel();
}

void IpodCard::buildColourDots()
{
    // The circles only change with the model.
    // A model of one colour, or of none, has nothing to choose from.
    const QList<device::ModelColour> choices =
        colour_.choices.size() > 1 ? colour_.choices : QList<device::ModelColour>();
    if (dotsModel_ == modelId_ && dots_.size() == choices.size())
        return;
    for (ColourDot *dot : std::as_const(dots_)) {
        colourGrid_->removeWidget(dot);
        dot->deleteLater();
    }
    dots_.clear();
    dotsModel_ = modelId_;
    for (const device::ModelColour &colour : choices) {
        auto *dot = new ColourDot(colour, colourRow_);
        connect(dot, &QAbstractButton::clicked, this,
                [this, key = colour.key] { chooseColour(key); });
        dots_.append(dot);
    }
    // Rows wrap at the width of the drawing, at least 112 px (16 px circles, 8 px apart).
    int columns = qMax(1, (kDrawingHeight + 8) / 24);
    const QSvgRenderer renderer(QStringLiteral(":/models/%1.svg").arg(drawingIdOf(modelId_)));
    if (renderer.isValid() && renderer.viewBoxF().height() > 0) {
        const int width =
            qRound(kDrawingHeight * renderer.viewBoxF().width() / renderer.viewBoxF().height());
        columns = qMax(columns, (width + 8) / 24);
    }
    for (int i = 0; i < dots_.size(); ++i)
        colourGrid_->addWidget(dots_.at(i), i / columns, i % columns);
    colourRow_->setMinimumWidth(qMax(0, qMin(int(dots_.size()), columns) * 24 - 8));
}

void IpodCard::chooseColour(const QString &key)
{
    // A click on the colour in use gives it up.
    const bool inUse = colour_.source == ColourSource::Choice && colour_.colour.key == key;
    choice_ = inUse ? QString() : key;
    QSettings settings;
    saveColourChoice(settings, serial_, choice_);
    applyColour();
}

void IpodCard::setUpdate(const QString &version)
{
    updateVersion_ = version;
    updateWizardButtons();
    updateButtonNames();
}

void IpodCard::setHealth(bool usable, const HealthLine &line)
{
    healthUsable_ = usable;
    healthText_ = line;
    updateWizardButtons();
    updateButtonNames();
}

void IpodCard::setWizardState(bool hasProgress, bool windowOpen, bool uninstalled)
{
    hasProgress_ = hasProgress;
    windowOpen_ = windowOpen;
    uninstalled_ = uninstalled;
    updateWizardButtons();
    updateButtonNames();
}

// Section 1.1: the table of the buttons the wizard adds, and "Show the wizard" while its window
// is open (the card then shows the iPod as held, with that one button).
void IpodCard::updateWizardButtons()
{
    // Update section 8: the flow in progress comes first.
    const bool update = updatable_ && !updateVersion_.isEmpty() && !hasProgress_;
    update_->setText(htr("Update available: TacetOS %1").arg(updateVersion_));
    update_->setVisible(update && !windowOpen_);
    // Health section 9: the line stays when a Resume is offered.
    const bool health = healthAllowed_ && healthUsable_;
    healthLine_->setText(healthText_.text);
    setRole(healthLine_, healthText_.style == HealthLine::Style::Danger ? "danger" : "secondary");
    healthLine_->setVisible(health && !healthText_.text.isEmpty());
    if (windowOpen_) {
        eject_->hide();
        bootLogo_->hide();
        health_->hide();
        open_->hide();
        more_->hide();
        uninstall_->hide();
        sync_->hide();
        wizard_->setText(htr("Show the wizard"));
        wizardAction_ = HomeAction::ShowWizard;
        wizard_->setVisible(true);
        wizard_->setEnabled(true);
        return;
    }
    // Sync section 10: "Show the sync" is the single button while its window is open.
    if (syncWindowOpen_) {
        eject_->hide();
        bootLogo_->hide();
        health_->hide();
        open_->hide();
        more_->hide();
        uninstall_->hide();
        wizard_->hide();
        sync_->setText(htr("Show the sync"));
        setRole(sync_, "primary");
        sync_->setToolTip(QString());
        sync_->setEnabled(true);
        sync_->setVisible(true);
        return;
    }
    // The window is closed: Eject and Open come back with the card's own table.
    eject_->setVisible(ejectShown_);
    bootLogo_->setVisible(bootLogoShown_);
    open_->setVisible(openShown_);
    more_->setVisible(openShown_ && openAction_ == HomeAction::Files);
    health_->setVisible(health && openShown_);
    // Sync section 10: the main button, except beside Update, which stays main. Uninstall is
    // secondary then. Off while the card is busy and while another iPod syncs.
    const bool sync = syncAllowed_ && !hasProgress_;
    sync_->setText(htr("Sync"));
    setRole(sync_, update ? "secondary" : "primary");
    sync_->setEnabled(!busy_ && !otherSyncing_ && !filesWriting_);
    sync_->setToolTip(otherSyncing_   ? htr("Another iPod is syncing.")
                      : filesWriting_ ? QCoreApplication::translate(
                                            "files", "Files are being changed on this iPod.")
                                      : QString());
    sync_->setVisible(sync);
    wizard_->setVisible(wizardShown_ && !(sync && !update));
    // Uninstall is secondary beside Install TacetOS on a Classic, beside Update, and beside Sync.
    uninstall_->setVisible(wizardShown_ && !hasProgress_ &&
                           ((!firmwareIsOurs_ && isClassic_ && !uninstalled_) || update || sync));
    // `ipod-files.md` section 6.9: nothing else writes or ejects while the files change.
    const QString writing =
        filesWriting_
            ? QCoreApplication::translate("files", "Files are being changed on this iPod.")
            : QString();
    eject_->setEnabled(!busy_ && !filesWriting_);
    for (QPushButton *button : {bootLogo_, uninstall_, wizard_})
        button->setEnabled(!filesWriting_);
    for (QPushButton *button : {eject_, uninstall_, wizard_})
        button->setToolTip(writing);
    if (!wizardShown_)
        return;
    if (sync && !update) {
        setRole(open_, "secondary");
        return;
    }
    if (hasProgress_) {
        wizard_->setText(htr("Resume"));
        wizardAction_ = HomeAction::ResumeWizard;
    } else if (update) {
        wizard_->setText(htr("Update"));
        wizardAction_ = HomeAction::UpdateWizard;
    } else if (firmwareIsOurs_) {
        wizard_->setText(htr("Uninstall"));
        wizardAction_ = HomeAction::UninstallWizard;
    } else {
        wizard_->setText(htr("Install TacetOS"));
        wizardAction_ = HomeAction::InstallWizard;
    }
    // With the wizard's main button, Files and Open become secondary.
    setRole(open_, "secondary");
}

void IpodCard::setSyncState(bool windowOpen, bool otherSyncing)
{
    // Section 4.3: the end of a sync is the end of a write on the volume.
    const bool ended = syncWindowOpen_ && !windowOpen;
    syncWindowOpen_ = windowOpen;
    otherSyncing_ = otherSyncing;
    updateWizardButtons();
    updateButtonNames();
    if (ended)
        refreshSpace();
}

void IpodCard::setFilesWriting(bool writing)
{
    // A write that ends changes the space bar, as a sync (`ipod-files.md` section 6.9).
    const bool ended = filesWriting_ && !writing;
    filesWriting_ = writing;
    updateWizardButtons();
    if (ended)
        refreshSpace();
}

void IpodCard::setNameInButtons(bool on)
{
    nameInButtons_ = on;
    updateButtonNames();
}

void IpodCard::updateButtonNames()
{
    // Section 9: the accessible name says the iPod when several are plugged in.
    const auto named = [this](const QString &text) {
        return nameInButtons_ ? QStringLiteral("%1 %2").arg(text, name_) : text;
    };
    eject_->setAccessibleName(named(eject_->text()));
    more_->setAccessibleName(named(more_->text()));
    open_->setAccessibleName(named(open_->text()));
    bootLogo_->setAccessibleName(named(bootLogo_->text()));
    health_->setAccessibleName(named(health_->text()));
    uninstall_->setAccessibleName(named(uninstall_->text()));
    sync_->setAccessibleName(named(sync_->text()));
    wizard_->setAccessibleName(named(wizard_->text()));
}

void IpodCard::drawModel()
{
    QFile file(QStringLiteral(":/models/%1.svg").arg(drawingId_));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QString svg = QString::fromUtf8(file.readAll());
    const QSvgRenderer renderer(svg.toUtf8());
    if (!renderer.isValid())
        return;
    const QSizeF view = renderer.viewBoxF().size();
    const int width =
        view.height() > 0 ? qRound(kDrawingHeight * view.width() / view.height()) : kDrawingHeight;
    // The zones take the colour of this iPod, when it is known (section 4.2).
    const QImage image = renderDrawing(svg, colour_.colour.face, colour_.colour.wheel,
                                       QSize(width, kDrawingHeight), devicePixelRatioF());
    drawing_->setPixmap(QPixmap::fromImage(image));
    drawing_->setFixedSize(width, kDrawingHeight);
}

void IpodCard::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    // The pixel ratio is known once the card is on a screen.
    drawModel();
}

} // namespace tacetos
