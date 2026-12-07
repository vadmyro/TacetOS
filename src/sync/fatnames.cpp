// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "fatnames.h"

#include <QStringList>

namespace tacetos::sync {

QString badCharacters(const QString &name)
{
    static const QString forbidden = QStringLiteral("\"*/:<>?\\|");
    QString found;
    for (const QChar c : name) {
        if ((c.unicode() < 32 || forbidden.contains(c)) && !found.contains(c))
            found.append(c);
    }
    return found;
}

NameProblem fatNameProblem(const QString &name)
{
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return NameProblem::Empty;
    if (!badCharacters(name).isEmpty())
        return NameProblem::BadCharacter;
    if (name.endsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char('.')))
        return NameProblem::BadEnd;
    if (name.size() > 255)
        return NameProblem::TooLong;
    return NameProblem::None;
}

bool reservedName(const QString &name)
{
    static const QStringList reserved = [] {
        QStringList list = {QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"),
                            QStringLiteral("NUL")};
        for (int i = 1; i <= 9; ++i) {
            list << QStringLiteral("COM%1").arg(i) << QStringLiteral("LPT%1").arg(i);
        }
        return list;
    }();
    return reserved.contains(name.section(QLatin1Char('.'), 0, 0), Qt::CaseInsensitive);
}

} // namespace tacetos::sync
