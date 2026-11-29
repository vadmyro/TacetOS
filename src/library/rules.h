// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QString>
#include <optional>

// The pure rules of docs/specs/library-rules.md sections 5 to 9, with the choices of D66.
// None of them depends on the locale (Q3).

namespace tacetos::library {

class ArtistTable;

// Section 6.3 with Q2: letters in lower case and accents removed (the combining marks
// U+0300 to U+036F after a decomposition), every other character kept as it is.
QString normalizeName(const QString &text);

// Section 5 with Q13: the text before the first `/`, then the first run of ASCII digits.
// Nothing when there is none. A run too long for an int gives the largest number.
std::optional<int> parseNumber(const QString &text);

// Section 5: the album artist when it is not empty, otherwise the artist.
QString sortingArtist(const QString &albumArtist, const QString &artist);

// Section 7 with Q6 and Q7. `table` is the artist table, or null to apply the cut at the
// comma everywhere.
QString mainArtist(const QString &artist, const ArtistTable *table);

// Section 6.3: the main artist (already computed) cut at the first run of spaces followed
// by `&`, `x` or `with` (lower case only) and a space.
QString firstName(const QString &main);

// Section 9 with Q11 and Q12. No default name: the result may be empty (Q10).
QString cleanName(const QString &text);

// Sections 7 and 9 with Q10: the cleaned name, or the default when it is empty.
QString artistFolder(const QString &albumArtist, const QString &artist, const ArtistTable *table);
QString albumFolder(const QString &album);

// Section 9: `[disc-][NN - ]Title.ext`. `fileName` is the name of the file on the computer
// (without its folder): it gives the extension, and the title when the tag is empty or
// cleans to nothing. The result keeps whatever cleaning leaves (Q10 gives no default title).
QString trackFileName(const QString &title, const QString &track, const QString &disc,
                      const QString &fileName);

} // namespace tacetos::library
