// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "models.h"

#include <QAbstractButton>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>

class QSettings;

namespace tacetos {

// The colour of the drawing of an iPod (docs/specs/home-screen.md section 4.2).

// Replaces the `fill` of the elements with the ids `face` and `wheel` in the text of an SVG, and
// nothing else. A colour that is not "#rrggbb", or an empty one, leaves its zone as it is, and so
// does a zone the drawing does not have. The same text and colours always give the same text.
QString recolourDrawing(const QString &svg, const QString &face, const QString &wheel);

// Draws the recoloured text on an image of `size` logical pixels at `ratio`. Transparent where
// the drawing is. A text that is not a valid drawing gives a null image.
QImage renderDrawing(const QString &svg, const QString &face, const QString &wheel,
                     const QSize &size, qreal ratio = 1.0);

enum class ColourSource {
    None,         // no colour known: the neutral drawing
    Choice,       // the user's choice
    Serial,       // the ending of the serial number
    SingleColour, // the model was sold in one colour only
};

struct DrawingColour
{
    ColourSource source = ColourSource::None;
    // Empty with no colour.
    device::ModelColour colour;
    // Every colour of the model, in the order of models.toml.
    QList<device::ModelColour> choices;

    bool hasColour() const { return source != ColourSource::None; }
    // The row of circles is shown while the colour is a choice or unknown, and when there is
    // something to choose from.
    bool showChoices() const
    {
        return (source == ColourSource::None || source == ColourSource::Choice) &&
               choices.size() > 1;
    }
};

// The first of: the choice (when it is a colour of the model), the ending of the serial number,
// the only colour of the model, none. An unknown model gives none, with no choices.
DrawingColour drawingColour(const QList<device::Model> &models, const QString &modelId,
                            const QString &serial, const QString &choiceKey);

// The choice kept for an iPod: `card/<serial>`, key `colour`. Nothing is read or written with no
// serial. An empty key removes the choice.
QString savedColourChoice(QSettings &settings, const QString &serial);
void saveColourChoice(QSettings &settings, const QString &serial, const QString &key);

// One circle of the row (16 px): the `face` colour of a colour of the model, a 1 px edge, and a
// 2 px ring when it is the colour in use.
class ColourDot : public QAbstractButton
{
    Q_OBJECT

public:
    ColourDot(const device::ModelColour &colour, QWidget *parent = nullptr);

    QString colourKey() const { return key_; }
    void setCurrent(bool current);
    bool isCurrent() const { return current_; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString key_;
    QColor fill_;
    bool current_ = false;
};

} // namespace tacetos
