// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "walk.h"

#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

// The tags written to an audio file (docs/specs/library.md section 5).

namespace tacetos::library {

// Section 5.1: the fields to change. A field without a value is not touched; an empty value
// removes the field from the file.
struct TagChanges
{
    std::optional<QString> title;
    std::optional<QString> artist;
    std::optional<QString> albumArtist;
    std::optional<QString> album;
    std::optional<QString> track;
    std::optional<QString> disc;
    std::optional<QStringList> grouping; // the categories, an empty list removes Grouping

    bool isEmpty() const;
    // The names of the fields to change, in a fixed order (for the journal).
    QStringList fieldNames() const;
};

// Section 5.3: how a write ended.
enum class WriteOutcome {
    Ok,
    FormatNotWritten,
    InvalidValue,
    OutsideLibrary,
    CopyFailed,
    SaveFailed,
    CheckFailed,
    ReplaceFailed,
};

// The name of the outcome in the journal and in the screens (`ok`, `format-not-written`...).
QString outcomeName(WriteOutcome outcome);

struct WriteResult
{
    WriteOutcome outcome = WriteOutcome::Ok;
    QString field;  // for `InvalidValue`: the name of the field
    QString error;  // the text of the error from TagLib or Qt, when there is one
    QString format; // the extension in lower case
    bool ok() const { return outcome == WriteOutcome::Ok; }
};

// Section 5.3: the steps where a test can make a write fail or change the copy.
enum class WriteStep {
    Copy,    // before the copy is made
    Save,    // before the changes are applied to the copy and it is saved
    Check,   // after the copy is saved, before it is read again
    Replace, // before the copy replaces the original
};

struct WriteHooks
{
    // Called at each step with the path of the temporary copy. False makes the step fail.
    // For the tests.
    std::function<bool(WriteStep, const QString &)> step;
};

// Section 5.1: true for the formats whose tags can be written.
bool isWritableFormat(const QString &format);

// Section 5.1: the first wrong value of the changes for this format, as the name of its
// field; empty when all are right.
QString firstInvalidField(const TagChanges &changes, const QString &format);

// Sections 3 and 5.3: the track of an absolute path as the walk would list it (path
// relative to the root, area, format), or nothing when the file is not inside an area of
// the root. `size` and `modified` are left at 0.
std::optional<WalkedFile> locateTrack(const QString &root, const QString &absolutePath);

// Section 5: writes the fields of `changes` to the file, through a copy. Never opens the
// original for writing. Safe to call from any thread, but not twice at once on one file.
WriteResult writeTags(const QString &root, const QString &absolutePath, const TagChanges &changes,
                      const WriteHooks &hooks = {});

} // namespace tacetos::library
