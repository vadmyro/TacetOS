// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QByteArray>
#include <QJsonValue>

// Writes JSON the way the files of the library are laid out (docs/specs/library.md sections
// 2 and 9): UTF-8, `\n` line ends, indented by 2 spaces. Qt's own writer indents by 4 and
// sorts the keys, so the known keys are written by hand and the rest goes through here.

namespace tacetos::library {

// A string, a number, a boolean or null, as it is written in JSON.
QByteArray jsonScalar(const QJsonValue &value);

// Any value; `indent` is the depth of the line it starts on. An array of scalars and an
// empty object or array stay on one line; the rest is spread over lines.
QByteArray jsonValue(const QJsonValue &value, int indent);

} // namespace tacetos::library
