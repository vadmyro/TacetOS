// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "home/drawingcolour.h"

#include "progress.h"

#include <QPaintEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QSvgRenderer>

namespace tacetos {

namespace {

constexpr int kDotSize = 16;

bool isHexColour(const QString &colour)
{
    static const QRegularExpression pattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    return pattern.match(colour).hasMatch();
}

// Sets the `fill` of the start tag that has the id `id`.
QString recolourZone(const QString &svg, const QString &id, const QString &colour)
{
    if (!isHexColour(colour))
        return svg;
    const QRegularExpression tag(QStringLiteral("<[A-Za-z][^<>]*\\sid=\"%1\"[^<>]*>").arg(id));
    const QRegularExpressionMatch found = tag.match(svg);
    if (!found.hasMatch())
        return svg;

    QString start = found.captured(0);
    const QRegularExpression fill(QStringLiteral("\\sfill=\"[^\"]*\""));
    const QString written = QStringLiteral(" fill=\"%1\"").arg(colour);
    const QRegularExpressionMatch old = fill.match(start);
    if (old.hasMatch()) {
        start.replace(old.capturedStart(), old.capturedLength(), written);
    } else {
        int at = start.size() - 1;
        if (start.endsWith(QLatin1String("/>")))
            at = start.size() - 2;
        start.insert(at, written);
    }
    QString out = svg;
    out.replace(found.capturedStart(), found.capturedLength(), start);
    return out;
}

} // namespace

QString recolourDrawing(const QString &svg, const QString &face, const QString &wheel)
{
    return recolourZone(recolourZone(svg, QStringLiteral("face"), face), QStringLiteral("wheel"),
                        wheel);
}

QImage renderDrawing(const QString &svg, const QString &face, const QString &wheel,
                     const QSize &size, qreal ratio)
{
    QSvgRenderer renderer(recolourDrawing(svg, face, wheel).toUtf8());
    if (!renderer.isValid() || size.isEmpty())
        return QImage();
    QImage image(size * ratio, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(size)));
    painter.end();
    return image;
}

DrawingColour drawingColour(const QList<device::Model> &models, const QString &modelId,
                            const QString &serial, const QString &choiceKey)
{
    DrawingColour result;
    if (modelId.isEmpty())
        return result;
    const device::Model *model = nullptr;
    for (const device::Model &m : models)
        if (m.id == modelId)
            model = &m;
    if (!model)
        return result;
    result.choices = model->colours;

    const auto find = [model](const QString &key) -> const device::ModelColour * {
        if (key.isEmpty())
            return nullptr;
        for (const device::ModelColour &c : model->colours)
            if (c.key == key)
                return &c;
        return nullptr;
    };

    // A model with a single colour has nothing to choose from or to guess.
    if (model->colours.size() == 1) {
        result.source = ColourSource::SingleColour;
        result.colour = model->colours.first();
        return result;
    }
    if (const auto *chosen = find(choiceKey)) {
        result.source = ColourSource::Choice;
        result.colour = *chosen;
        return result;
    }
    const device::ColourMatch match = device::colourFromSerial(models, serial, modelId);
    if (const auto *fromSerial = match.isValid() ? find(match.colourKey) : nullptr) {
        result.source = ColourSource::Serial;
        result.colour = *fromSerial;
    }
    return result;
}

namespace {

QString colourKeyOf(const QString &serial)
{
    return QStringLiteral("card/%1/colour").arg(wizard::ProgressStore::safeSerial(serial));
}

} // namespace

QString savedColourChoice(QSettings &settings, const QString &serial)
{
    if (serial.isEmpty())
        return QString();
    return settings.value(colourKeyOf(serial)).toString();
}

void saveColourChoice(QSettings &settings, const QString &serial, const QString &key)
{
    if (serial.isEmpty())
        return;
    if (key.isEmpty())
        settings.remove(colourKeyOf(serial));
    else
        settings.setValue(colourKeyOf(serial), key);
}

ColourDot::ColourDot(const device::ModelColour &colour, QWidget *parent)
    : QAbstractButton(parent), key_(colour.key), fill_(colour.face)
{
    setObjectName(QStringLiteral("colourDot_%1").arg(colour.key));
    setFixedSize(kDotSize, kDotSize);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setToolTip(colour.name);
    setAccessibleName(colour.name);
}

void ColourDot::setCurrent(bool current)
{
    if (current_ == current)
        return;
    current_ = current;
    update();
}

QSize ColourDot::sizeHint() const
{
    return QSize(kDotSize, kDotSize);
}

void ColourDot::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // The circle is 12 px inside a ring of 2 px, so the row keeps its 16 px whatever the state.
    const QRectF circle = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
    painter.setPen(QPen(palette().color(QPalette::Mid), 1));
    painter.setBrush(fill_);
    painter.drawEllipse(circle);
    if (current_) {
        painter.setPen(QPen(palette().color(QPalette::Highlight), 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(rect()).adjusted(1, 1, -1, -1));
    }
    if (hasFocus()) {
        painter.setPen(QPen(palette().color(QPalette::Highlight), 1, Qt::DotLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
}

} // namespace tacetos
