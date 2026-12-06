// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "style/palette.h"

namespace tacetos {

Palette Palette::light()
{
    Palette p;
    p.window = QColor(QStringLiteral("#F6F5F2"));
    p.card = QColor(QStringLiteral("#FFFFFF"));
    p.text = QColor(QStringLiteral("#1C1F24"));
    p.textSecondary = QColor(QStringLiteral("#5C6068"));
    p.border = QColor(QStringLiteral("#E3E1DC"));
    p.accent = QColor(QStringLiteral("#FF5A4E"));
    p.danger = QColor(QStringLiteral("#C2362B"));
    p.spacePhotos = QColor(QStringLiteral("#2F7D8C"));
    p.spaceOther = QColor(QStringLiteral("#8A8E96"));
    p.button = QColor(QStringLiteral("#1C1F24"));
    p.buttonText = QColor(QStringLiteral("#F6F5F2"));
    p.buttonHover = QColor(QStringLiteral("#33373E"));
    return p;
}

Palette Palette::dark()
{
    Palette p;
    p.window = QColor(QStringLiteral("#1C1F24"));
    p.card = QColor(QStringLiteral("#262A31"));
    p.text = QColor(QStringLiteral("#F6F5F2"));
    p.textSecondary = QColor(QStringLiteral("#A9ADB4"));
    p.border = QColor(QStringLiteral("#353A42"));
    p.accent = QColor(QStringLiteral("#FF5A4E"));
    p.danger = QColor(QStringLiteral("#FF7A70"));
    p.spacePhotos = QColor(QStringLiteral("#4FA3B3"));
    p.spaceOther = QColor(QStringLiteral("#7A7F88"));
    p.button = QColor(QStringLiteral("#F6F5F2"));
    p.buttonText = QColor(QStringLiteral("#1C1F24"));
    p.buttonHover = QColor(QStringLiteral("#E3E1DC"));
    return p;
}

QPalette Palette::toQPalette() const
{
    QPalette pal;
    pal.setColor(QPalette::Window, window);
    pal.setColor(QPalette::WindowText, text);
    pal.setColor(QPalette::Base, card);
    pal.setColor(QPalette::AlternateBase, window);
    pal.setColor(QPalette::Text, text);
    pal.setColor(QPalette::PlaceholderText, textSecondary);
    pal.setColor(QPalette::Button, card);
    pal.setColor(QPalette::ButtonText, text);
    pal.setColor(QPalette::ToolTipBase, card);
    pal.setColor(QPalette::ToolTipText, text);
    pal.setColor(QPalette::Highlight, accent);
    pal.setColor(QPalette::Mid, border);
    pal.setColor(QPalette::Link, spacePhotos);
    pal.setColor(QPalette::LinkVisited, spaceOther);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, textSecondary);
    pal.setColor(QPalette::Disabled, QPalette::Text, textSecondary);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, textSecondary);
    return pal;
}

QString styleSheet(const Palette &p)
{
    const QString css = QStringLiteral(R"(
QMainWindow, QScrollArea {
    background: %1;
    border: none;
}
QLabel {
    color: %3;
    background: transparent;
}
QLabel[role="secondary"] {
    color: %4;
}
QLabel[role="danger"] {
    color: %7;
}
QComboBox[role="danger"] {
    color: %7;
}
QLabel[role="accent"] {
    color: %6;
}
QLineEdit[invalid="true"] {
    border: 1px solid %7;
}
QFrame[role="header"] {
    background: %1;
    border: none;
    border-bottom: 1px solid %5;
}
QFrame[role="card"] {
    background: %2;
    border: 1px solid %5;
    border-radius: 12px;
}
QFrame[role="banner-done"], QFrame[role="banner-failed"] {
    background: %1;
    border: none;
    border-left: 3px solid %6;
}
QFrame[role="banner-failed"] {
    border-left-color: %7;
}
QFrame[role="banner-done"], QFrame[role="banner-failed"] {
    border-top-left-radius: 11px;
    border-top-right-radius: 11px;
}
QFrame[role="dot-accent"], QFrame[role="dot-secondary"], QFrame[role="dot-danger"] {
    border: none;
    border-radius: 4px;
}
QFrame[role="dot-accent"] {
    background: %6;
}
QFrame[role="dot-secondary"] {
    background: %4;
}
QFrame[role="dot-danger"] {
    background: %7;
}
QFrame[role="dot-photos"], QFrame[role="dot-other"], QFrame[role="dot-track"] {
    border: none;
    border-radius: 4px;
}
QFrame[role="dot-photos"] {
    background: %11;
}
QFrame[role="dot-other"] {
    background: %12;
}
QFrame[role="dot-track"] {
    background: %5;
}
QPushButton {
    background: transparent;
    color: %3;
    border: 1px solid %5;
    border-radius: 8px;
    padding: 6px 16px;
}
QPushButton:hover {
    background: %1;
}
QPushButton[role="primary"] {
    background: %8;
    color: %9;
    border: 1px solid %8;
}
QPushButton[role="primary"]:hover {
    background: %10;
    border-color: %10;
}
QPushButton[role="danger"] {
    background: %7;
    color: %9;
    border: 1px solid %7;
}
QPushButton[role="danger"]:hover {
    border: 1px solid %3;
}
QPushButton:disabled, QPushButton[role="primary"]:disabled, QPushButton[role="danger"]:disabled {
    background: transparent;
    color: %4;
    border: 1px solid %5;
}
QPushButton:focus {
    border: 2px solid %6;
    padding: 5px 15px;
}
QLabel#bootLogoPreview {
    border: 1px solid %5;
    border-radius: 8px;
    padding: 8px;
}
QProgressBar#busyBar {
    background: %5;
    border: none;
    border-radius: 3px;
    max-height: 6px;
    text-align: center;
}
QProgressBar#busyBar::chunk {
    background: %6;
    border-radius: 3px;
}
QWidget[role="sidebar"] {
    background: %1;
    border: none;
    border-right: 1px solid %5;
}
QPushButton[role="sidebar-item"] {
    background: transparent;
    border: none;
    border-left: 3px solid transparent;
    border-radius: 0;
    padding: 0;
    text-align: left;
}
QPushButton[role="sidebar-item"]:hover {
    background: %5;
}
QPushButton[role="sidebar-item"]:checked {
    background: %2;
    border-left: 3px solid %6;
}
QPushButton[role="link"] {
    background: transparent;
    border: none;
    color: %3;
    padding: 0;
    text-decoration: underline;
}
QTableView#trackTable {
    background: %2;
    border: none;
    gridline-color: transparent;
    outline: none;
}
QTableView#trackTable::item {
    padding: 0 8px;
}
QTableView#trackTable::item:selected {
    background: %5;
    color: %3;
}
QTableView#trackTable QHeaderView::section {
    background: %2;
    color: %4;
    border: none;
    border-bottom: 1px solid %5;
    padding: 0 8px;
}
QProgressBar#scanBar {
    background: %5;
    border: none;
    border-radius: 2px;
}
QProgressBar#scanBar::chunk {
    background: %6;
    border-radius: 2px;
}
QProgressBar#bigProgressBar {
    background: %5;
    border: none;
    border-radius: 6px;
}
QProgressBar#bigProgressBar::chunk {
    background: %6;
    border-radius: 6px;
}
)");
    return css.arg(p.window.name(),        // %1
                   p.card.name(),          // %2
                   p.text.name(),          // %3
                   p.textSecondary.name(), // %4
                   p.border.name(),        // %5
                   p.accent.name(),        // %6
                   p.danger.name(),        // %7
                   p.button.name(),        // %8
                   p.buttonText.name(),    // %9
                   p.buttonHover.name(),   // %10
                   p.spacePhotos.name(),   // %11
                   p.spaceOther.name());   // %12
}

} // namespace tacetos
