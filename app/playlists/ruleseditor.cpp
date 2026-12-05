// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "playlists/ruleseditor.h"

#include "playlists/playlistsection.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <playlistconstants.h>
#include <rules.h>

namespace tacetos {

namespace pl = playlists;

namespace {

constexpr int kDaysMax = 36500;
constexpr int kYearMax = 9999;

QList<pl::SmartOp> operatorsOf(pl::SmartField field)
{
    using Op = pl::SmartOp;
    switch (field) {
    case pl::SmartField::Genre:
    case pl::SmartField::Language:
        return {Op::Is, Op::IsNot};
    case pl::SmartField::Category:
        return {Op::Has, Op::HasNot};
    case pl::SmartField::Artist:
        return {Op::Is, Op::IsNot, Op::Contains};
    case pl::SmartField::Year:
        return {Op::Is, Op::Before, Op::After, Op::Between};
    case pl::SmartField::Added:
        return {Op::InLastDays, Op::NotInLastDays};
    case pl::SmartField::Folder:
        break;
    }
    return {Op::In};
}

QString operatorText(pl::SmartOp op)
{
    const QString texts[] = {RulesEditor::tr("is"),          RulesEditor::tr("is not"),
                             RulesEditor::tr("has"),         RulesEditor::tr("has not"),
                             RulesEditor::tr("contains"),    RulesEditor::tr("before"),
                             RulesEditor::tr("after"),       RulesEditor::tr("between"),
                             RulesEditor::tr("in the last"), RulesEditor::tr("not in the last"),
                             RulesEditor::tr("in")};
    return texts[int(op)];
}

bool inAnArea(const QString &folder)
{
    const QString area = folder.section(QLatin1Char('/'), 0, 0);
    return area == QLatin1String("Music") || area == QLatin1String("Podcasts") ||
           area == QLatin1String("Audiobooks");
}

} // namespace

RulesEditor::RulesEditor(Context context, bool isNew, const QString &name,
                         const pl::SmartDefinition &definition, QWidget *parent)
    : QDialog(parent), context_(std::move(context)), base_(definition)
{
    setObjectName(QStringLiteral("rulesEditor"));
    setWindowTitle(isNew ? tr("New smart playlist") : tr("Edit rules"));
    setMinimumWidth(560);
    pickFolder_ = [this](const QString &root) {
        return QFileDialog::getExistingDirectory(this, tr("Folder"), root);
    };

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    name_ = new QLineEdit(name, this);
    form->addRow(tr("Name"), name_);
    nameReason_ = new QLabel(this);
    nameReason_->setProperty("role", QStringLiteral("danger"));
    form->addRow(QString(), nameReason_);
    auto *matchLine = new QHBoxLayout;
    match_ = new QComboBox(this);
    match_->addItems({tr("all"), tr("any")});
    match_->setCurrentIndex(int(definition.match));
    matchLine->addWidget(match_);
    matchLine->addWidget(new QLabel(tr("of these rules:"), this), 1);
    form->addRow(tr("Match"), matchLine);
    layout->addLayout(form);

    rules_ = new QVBoxLayout;
    layout->addLayout(rules_);
    auto *addLine = new QHBoxLayout;
    add_ = new QPushButton(tr("Add a rule"), this);
    add_->setAutoDefault(false);
    addLine->addWidget(add_);
    addLine->addStretch(1);
    layout->addLayout(addLine);
    folderError_ = new QLabel(this);
    folderError_->setProperty("role", QStringLiteral("danger"));
    folderError_->hide();
    layout->addWidget(folderError_);

    auto *limitLine = new QHBoxLayout;
    limited_ = new QCheckBox(tr("Limit to"), this);
    limited_->setChecked(definition.limit > 0);
    limit_ = new QSpinBox(this);
    limit_->setRange(1, pl::kSmartLimitMax);
    limit_->setValue(definition.limit > 0 ? definition.limit : 50);
    limit_->setEnabled(limited_->isChecked());
    limitLine->addWidget(limited_);
    limitLine->addWidget(limit_);
    limitLine->addWidget(new QLabel(tr("tracks"), this), 1);
    layout->addLayout(limitLine);

    auto *orderForm = new QFormLayout;
    order_ = new QComboBox(this);
    order_->addItems({tr("Library order"), tr("File order"), tr("Title"), tr("Newest added first"),
                      tr("Oldest added first"), tr("Newest year first"), tr("Oldest year first"),
                      tr("Random")});
    order_->setCurrentIndex(int(definition.order));
    orderForm->addRow(tr("Order"), order_);
    layout->addLayout(orderForm);

    count_ = new QLabel(this);
    layout->addWidget(count_);
    auto *buttons = new QDialogButtonBox(this);
    buttons->addButton(tr("Cancel"), QDialogButtonBox::RejectRole);
    save_ = buttons->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
    save_->setDefault(true);
    layout->addWidget(buttons);

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(pl::kSmartCountDelayMs);
    connect(timer_, &QTimer::timeout, this, &RulesEditor::count);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(name_, &QLineEdit::textChanged, this, &RulesEditor::changed);
    connect(match_, &QComboBox::currentIndexChanged, this, &RulesEditor::changed);
    connect(order_, &QComboBox::currentIndexChanged, this, &RulesEditor::changed);
    connect(limit_, &QSpinBox::valueChanged, this, &RulesEditor::changed);
    connect(limited_, &QCheckBox::toggled, this, [this](bool on) {
        limit_->setEnabled(on);
        changed();
    });
    connect(add_, &QPushButton::clicked, this, [this] {
        addRule({});
        changed();
    });

    for (const pl::SmartRule &rule : definition.rules)
        addRule(rule);
    changed();
}

RulesEditor::~RulesEditor()
{
    qDeleteAll(rows_);
}

QString RulesEditor::name() const
{
    return name_->text();
}

pl::SmartDefinition RulesEditor::definition() const
{
    pl::SmartDefinition result = base_;
    result.match = pl::SmartMatch(match_->currentIndex());
    result.order = pl::SmartOrder(order_->currentIndex());
    result.limit = limited_->isChecked() ? limit_->value() : 0;
    // A playlist that becomes random gets its first shuffle.
    if (result.order == pl::SmartOrder::Random && base_.order != pl::SmartOrder::Random)
        result.seed = QRandomGenerator::global()->bounded(1, 1000000000);
    result.rules.clear();
    for (const RuleRow *row : rows_)
        result.rules << ruleOf(*row);
    return result;
}

void RulesEditor::addRule(const pl::SmartRule &rule)
{
    auto *row = new RuleRow;
    rows_ << row;
    row->unknownKeys = rule.unknown;
    row->widget = new QWidget(this);
    auto *line = new QHBoxLayout(row->widget);
    line->setContentsMargins(0, 0, 0, 0);
    row->field = new QComboBox(row->widget);
    row->field->addItems({tr("Genre"), tr("Language"), tr("Category"), tr("Artist"), tr("Year"),
                          tr("Added"), tr("Folder")});
    row->field->setCurrentIndex(int(rule.field));
    row->op = new QComboBox(row->widget);
    row->choice = new QComboBox(row->widget);
    row->unknown = new QLabel(tr("Not in your rules"), row->widget);
    row->unknown->setProperty("role", QStringLiteral("danger"));
    row->text = new QLineEdit(row->widget);
    row->number = new QSpinBox(row->widget);
    row->numberUnit = new QLabel(row->widget);
    row->numberTo = new QSpinBox(row->widget);
    row->numberTo->setRange(1, kYearMax);
    row->folder = new QLineEdit(row->widget);
    row->folder->setReadOnly(true);
    row->chooseFolder = new QPushButton(tr("Choose..."), row->widget);
    row->chooseFolder->setAutoDefault(false);
    row->remove = new QPushButton(QStringLiteral("-"), row->widget);
    row->remove->setAutoDefault(false);
    row->remove->setFixedWidth(40);
    row->remove->setAccessibleName(tr("Remove this rule"));
    line->addWidget(row->field);
    line->addWidget(row->op);
    for (QWidget *value : {static_cast<QWidget *>(row->choice), static_cast<QWidget *>(row->text),
                           static_cast<QWidget *>(row->folder)})
        line->addWidget(value, 1);
    line->addWidget(row->unknown);
    line->addWidget(row->chooseFolder);
    line->addWidget(row->number);
    line->addWidget(row->numberUnit);
    line->addWidget(row->numberTo);
    line->addStretch();
    line->addWidget(row->remove);
    rules_->addWidget(row->widget);

    // The ranges first: they depend on the field.
    fillOperators(*row, rule.op);
    fillChoices(*row, rule.text);
    showValue(*row);
    if (rule.field == pl::SmartField::Artist)
        row->text->setText(rule.text);
    if (rule.field == pl::SmartField::Folder)
        row->folder->setText(rule.text);
    if (rule.number > 0)
        row->number->setValue(int(rule.number));
    if (rule.numberTo > 0)
        row->numberTo->setValue(int(rule.numberTo));

    connect(row->field, &QComboBox::currentIndexChanged, this, [this, row] {
        fillOperators(*row, pl::SmartOp::Is);
        fillChoices(*row, {});
        showValue(*row);
        changed();
    });
    connect(row->op, &QComboBox::currentIndexChanged, this, [this, row] {
        showValue(*row);
        changed();
    });
    connect(row->choice, &QComboBox::currentIndexChanged, this, [this, row] {
        showValue(*row);
        changed();
    });
    connect(row->text, &QLineEdit::textChanged, this, &RulesEditor::changed);
    connect(row->number, &QSpinBox::valueChanged, this, &RulesEditor::changed);
    connect(row->numberTo, &QSpinBox::valueChanged, this, &RulesEditor::changed);
    connect(row->chooseFolder, &QPushButton::clicked, this, [this, row] { chooseFolder(row); });
    // Queued: the button goes away with its line.
    connect(
        row->remove, &QPushButton::clicked, this, [this, row] { removeRule(row); },
        Qt::QueuedConnection);
}

void RulesEditor::fillOperators(RuleRow &row, pl::SmartOp wanted)
{
    const QSignalBlocker blocker(row.op);
    row.op->clear();
    for (const pl::SmartOp op : operatorsOf(pl::SmartField(row.field->currentIndex())))
        row.op->addItem(operatorText(op), int(op));
    row.op->setCurrentIndex(std::max(0, row.op->findData(int(wanted))));
}

// The data of an item is false for a value that the settings no longer have.
void RulesEditor::fillChoices(RuleRow &row, const QString &wanted)
{
    const QSignalBlocker blocker(row.choice);
    row.choice->clear();
    QStringList values;
    const auto field = pl::SmartField(row.field->currentIndex());
    if (field == pl::SmartField::Genre)
        values = context_.settings.genres;
    else if (field == pl::SmartField::Language)
        values = context_.settings.languages;
    else if (field == pl::SmartField::Category)
        values = context_.settings.categories + context_.foundCategories;
    else
        return;
    for (const QString &value : std::as_const(values))
        row.choice->addItem(value, true);
    if (wanted.isEmpty())
        return;
    const QString key = library::normalizeName(wanted);
    for (int i = 0; i < values.size(); ++i) {
        if (library::normalizeName(values.at(i)) == key) {
            row.choice->setCurrentIndex(i);
            return;
        }
    }
    // Kept as it is; red for a genre or a language.
    row.choice->addItem(wanted, field == pl::SmartField::Category);
    if (field != pl::SmartField::Category)
        row.choice->setItemData(row.choice->count() - 1, QColor(Qt::red), Qt::ForegroundRole);
    row.choice->setCurrentIndex(row.choice->count() - 1);
}

void RulesEditor::showValue(RuleRow &row)
{
    const auto field = pl::SmartField(row.field->currentIndex());
    const auto op = pl::SmartOp(row.op->currentData().toInt());
    const bool choice = field == pl::SmartField::Genre || field == pl::SmartField::Language ||
                        field == pl::SmartField::Category;
    const bool added = field == pl::SmartField::Added;
    const bool number = added || field == pl::SmartField::Year;
    const bool between = op == pl::SmartOp::Between;
    const bool unknown =
        choice && row.choice->currentIndex() >= 0 && !row.choice->currentData().toBool();
    row.choice->setVisible(choice);
    row.choice->setProperty("role", unknown ? QStringLiteral("danger") : QString());
    row.choice->style()->unpolish(row.choice);
    row.choice->style()->polish(row.choice);
    row.unknown->setVisible(unknown);
    row.text->setVisible(field == pl::SmartField::Artist);
    row.folder->setVisible(field == pl::SmartField::Folder);
    row.chooseFolder->setVisible(field == pl::SmartField::Folder);
    row.number->setVisible(number);
    const int max = added ? kDaysMax : kYearMax;
    if (number && row.number->maximum() != max) {
        const QSignalBlocker blocker(row.number);
        row.number->setRange(1, max);
        row.number->setValue(added ? 30 : QDate::currentDate().year());
        row.numberTo->setValue(QDate::currentDate().year());
    }
    row.numberUnit->setVisible(added || between);
    row.numberUnit->setText(added ? tr("days") : tr("and"));
    row.numberTo->setVisible(between);
}

void RulesEditor::removeRule(RuleRow *row)
{
    if (!rows_.removeOne(row))
        return;
    row->widget->hide();
    row->widget->deleteLater();
    delete row;
    changed();
}

void RulesEditor::chooseFolder(RuleRow *row)
{
    const QString chosen = pickFolder_(context_.root);
    if (chosen.isEmpty())
        return;
    const QString relative = QDir(context_.root).relativeFilePath(chosen);
    const bool allowed = inAnArea(relative);
    folderError_->setText(tr("Choose a folder inside Music, Podcasts or Audiobooks."));
    folderError_->setVisible(!allowed);
    if (allowed) {
        row->folder->setText(relative);
        changed();
    }
}

pl::SmartRule RulesEditor::ruleOf(const RuleRow &row) const
{
    pl::SmartRule rule;
    rule.field = pl::SmartField(row.field->currentIndex());
    rule.op = pl::SmartOp(row.op->currentData().toInt());
    rule.unknown = row.unknownKeys;
    switch (rule.field) {
    case pl::SmartField::Genre:
    case pl::SmartField::Language:
    case pl::SmartField::Category:
        rule.text = row.choice->currentText();
        break;
    case pl::SmartField::Artist:
        rule.text = row.text->text();
        break;
    case pl::SmartField::Folder:
        rule.text = row.folder->text();
        break;
    case pl::SmartField::Year:
    case pl::SmartField::Added:
        rule.number = row.number->value();
        if (rule.op == pl::SmartOp::Between)
            rule.numberTo = row.numberTo->value();
        break;
    }
    return rule;
}

// Save is off for a name that cannot be used and for a rule with no value.
void RulesEditor::changed()
{
    const QString error = context_.nameError(name_->text());
    nameReason_->setText(error.isEmpty() ? QString() : PlaylistSection::errorText(error));
    nameReason_->setVisible(!error.isEmpty());
    bool complete = true;
    for (const RuleRow *row : std::as_const(rows_)) {
        const pl::SmartRule rule = ruleOf(*row);
        const bool number =
            rule.field == pl::SmartField::Year || rule.field == pl::SmartField::Added;
        complete = complete && (number || !rule.text.trimmed().isEmpty());
    }
    save_->setEnabled(error.isEmpty() && complete);
    timer_->start();
}

void RulesEditor::count()
{
    const auto n = pl::evaluate(definition(), context_.tracks, context_.settings,
                                QDateTime::currentMSecsSinceEpoch())
                       .size();
    count_->setText(n == 1 ? tr("1 track matches") : tr("%1 tracks match").arg(n));
}

} // namespace tacetos
