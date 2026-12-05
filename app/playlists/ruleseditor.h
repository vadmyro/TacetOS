// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The editor of the rules of a smart playlist (docs/specs/playlists.md 9.3).
#pragma once

#include <QDialog>
#include <cache.h>
#include <functional>
#include <settings.h>
#include <smart.h>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTimer;
class QVBoxLayout;

namespace tacetos {

class RulesEditor : public QDialog
{
    Q_OBJECT

public:
    struct Context
    {
        QString root; // the library folder
        QList<library::CachedTrack> tracks;
        library::LibrarySettings settings;
        QStringList foundCategories; // those of the tracks that the settings do not know
        // The error of the store for a name ("taken", "empty"...), empty when it can be used.
        std::function<QString(const QString &)> nameError;
    };
    // The folder chosen in the dialog of the system, empty when the user cancels.
    using FolderPicker = std::function<QString(const QString &root)>;

    // One line of the dialog. The widgets that do not fit the field and operator are hidden.
    struct RuleRow
    {
        QWidget *widget = nullptr;
        QComboBox *field = nullptr;
        QComboBox *op = nullptr;
        QComboBox *choice = nullptr; // genre, language, category
        QLabel *unknown = nullptr;   // "Not in your rules"
        QLineEdit *text = nullptr;   // artist
        QSpinBox *number = nullptr;  // year, or days
        QLabel *numberUnit = nullptr;
        QSpinBox *numberTo = nullptr; // the second year of `between`
        QLineEdit *folder = nullptr;
        QPushButton *chooseFolder = nullptr;
        QPushButton *remove = nullptr;
        QJsonObject unknownKeys;
    };

    // `isNew` picks the title. `definition` gives the lines and what is written back.
    RulesEditor(Context context, bool isNew, const QString &name,
                const playlists::SmartDefinition &definition, QWidget *parent = nullptr);
    ~RulesEditor() override;

    QString name() const;
    playlists::SmartDefinition definition() const;

    void setFolderPicker(FolderPicker picker) { pickFolder_ = std::move(picker); }

    QLineEdit *nameField() const { return name_; }
    QLabel *nameReason() const { return nameReason_; }
    QComboBox *matchBox() const { return match_; }
    QPushButton *addRuleButton() const { return add_; }
    qsizetype ruleCount() const { return rows_.size(); }
    const RuleRow &rule(qsizetype index) const { return *rows_.at(index); }
    QCheckBox *limitBox() const { return limited_; }
    QSpinBox *limitSpin() const { return limit_; }
    QComboBox *orderBox() const { return order_; }
    QLabel *folderError() const { return folderError_; }
    QLabel *matchCount() const { return count_; }
    QPushButton *saveButton() const { return save_; }

private:
    void addRule(const playlists::SmartRule &rule);
    void fillOperators(RuleRow &row, playlists::SmartOp wanted);
    void fillChoices(RuleRow &row, const QString &wanted);
    void showValue(RuleRow &row);
    void removeRule(RuleRow *row);
    void chooseFolder(RuleRow *row);
    playlists::SmartRule ruleOf(const RuleRow &row) const;
    void changed();
    void count();

    Context context_;
    playlists::SmartDefinition base_; // keeps the seed and the unknown keys
    FolderPicker pickFolder_;
    QList<RuleRow *> rows_;
    QLineEdit *name_;
    QLabel *nameReason_;
    QComboBox *match_;
    QVBoxLayout *rules_;
    QPushButton *add_;
    QCheckBox *limited_;
    QSpinBox *limit_;
    QComboBox *order_;
    QLabel *folderError_;
    QLabel *count_;
    QPushButton *save_;
    QTimer *timer_;
};

} // namespace tacetos
