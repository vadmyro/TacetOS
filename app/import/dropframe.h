// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QFrame>
#include <QList>
#include <QUrl>

class QLabel;
class QMimeData;

namespace tacetos {

// What a drag from outside holds (docs/specs/import.md section 17.1).
enum class DropKind {
    None,        // nothing the window takes: not local files
    Import,      // audio, folders, zips, playlists
    Lists,       // only `csv`, `tsv`, `txt`
    Both,        // both of them
    ChooseFirst, // the library is not set: "Choose your music folder first."
};

// The drag holds local files and folders only (`hasUrls`, every URL `isLocalFile`).
bool isLocalDrop(const QMimeData *data);
// The kind of a list of local paths, by the extensions of section 3.
DropKind classifyDrop(const QStringList &paths);

// The frame over the page while a drag is over the window: 2 px accent border, 8 px radius, the
// card colour at 90 %, the text in the large style in its middle.
class DropFrame : public QFrame
{
    Q_OBJECT

public:
    explicit DropFrame(QWidget *parent = nullptr);

    void setKind(DropKind kind);
    DropKind kind() const { return kind_; }
    QString text() const;
    QLabel *label() const { return label_; }

private:
    DropKind kind_ = DropKind::None;
    QLabel *label_;
};

} // namespace tacetos
