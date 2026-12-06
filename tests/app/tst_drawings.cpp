// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// Every model of models/models.toml has a drawing in app/resources/models/, and
// the drawings follow the rules of app/resources/models/README.md.

#include "home/drawingcolour.h"
#include "models.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QTest>

namespace {

const QString kGenericId = QStringLiteral("generic");

QString drawingPath(const QString &id)
{
    return QStringLiteral(":/models/%1.svg").arg(id);
}

QStringList modelIds()
{
    const auto list = tacetos::device::loadModels(QStringLiteral(TACETOS_MODELS_TOML));
    QStringList ids;
    for (const auto &model : list.models)
        ids.append(model.id);
    return ids;
}

QStringList allIds()
{
    return modelIds() + QStringList{kGenericId};
}

} // namespace

class TestDrawings : public QObject
{
    Q_OBJECT

private slots:
    void modelListIsRead();
    void everyModelHasADrawing();
    void noDrawingWithoutAModel();
    void drawingsAreValid();
    void viewBoxHeightIsTheSame();
    void onlyTinyFeatures();
    void drawingsPaint();
    void everyDrawingHasTheTwoZones();
    void recolouringTouchesOnlyTheFills();
    void recolouringChangesTheZonesOnly();
    void sameTextSameImage();
    void badColoursAndMissingZones();
};

void TestDrawings::modelListIsRead()
{
    const auto list = tacetos::device::loadModels(QStringLiteral(TACETOS_MODELS_TOML));
    QVERIFY2(list.error.isEmpty(), qPrintable(list.error));
    QCOMPARE(list.models.size(), 10);
}

void TestDrawings::everyModelHasADrawing()
{
    for (const QString &id : allIds())
        QVERIFY2(QFile::exists(drawingPath(id)), qPrintable(id));
}

void TestDrawings::noDrawingWithoutAModel()
{
    QStringList found = QDir(QStringLiteral(":/models")).entryList({QStringLiteral("*.svg")});
    QStringList expected;
    for (const QString &id : allIds())
        expected.append(id + QStringLiteral(".svg"));
    found.sort();
    expected.sort();
    QCOMPARE(found, expected);
}

void TestDrawings::drawingsAreValid()
{
    for (const QString &id : allIds()) {
        QSvgRenderer renderer(drawingPath(id));
        QVERIFY2(renderer.isValid(), qPrintable(id));
        // A drawing with no viewBox would not scale with the card.
        QVERIFY2(renderer.viewBoxF().width() > 0, qPrintable(id));
        QVERIFY2(renderer.viewBoxF().height() > 0, qPrintable(id));
    }
}

void TestDrawings::viewBoxHeightIsTheSame()
{
    const qreal expected = QSvgRenderer(drawingPath(kGenericId)).viewBoxF().height();
    for (const QString &id : allIds()) {
        QSvgRenderer renderer(drawingPath(id));
        QCOMPARE(renderer.viewBoxF().height(), expected);
        QCOMPARE(renderer.viewBoxF().topLeft(), QPointF(0, 0));
    }
}

void TestDrawings::onlyTinyFeatures()
{
    // No text, picture, script, style sheet or filter: flat shapes with
    // presentation attributes only.
    const QStringList forbidden = {
        QStringLiteral("<text"),    QStringLiteral("<image"),   QStringLiteral("<script"),
        QStringLiteral("<style"),   QStringLiteral("<filter"),  QStringLiteral("<foreignObject"),
        QStringLiteral("style=\""), QStringLiteral("class=\""),
    };
    for (const QString &id : allIds()) {
        QFile file(drawingPath(id));
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(id));
        const QString content = QString::fromUtf8(file.readAll());
        QVERIFY2(content.contains(QStringLiteral("baseProfile=\"tiny\"")), qPrintable(id));
        for (const QString &word : forbidden)
            QVERIFY2(!content.contains(word), qPrintable(id + QStringLiteral(": ") + word));
    }
}

void TestDrawings::drawingsPaint()
{
    for (const QString &id : allIds()) {
        QSvgRenderer renderer(drawingPath(id));
        QImage image(120, 200, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            renderer.render(&painter);
        }
        // The body is drawn in the middle of the picture.
        QVERIFY2(qAlpha(image.pixel(60, 100)) == 255, qPrintable(id));
        // The corner is outside the rounded body.
        QCOMPARE(qAlpha(image.pixel(0, 0)), 0);
    }
}

namespace {

QString svgText(const QString &id)
{
    QFile file(drawingPath(id));
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

QImage render(const QString &svg, const QString &face, const QString &wheel)
{
    const QSizeF view = QSvgRenderer(svg.toUtf8()).viewBoxF().size();
    return tacetos::renderDrawing(svg, face, wheel, view.toSize());
}

QSet<QPair<int, int>> differences(const QImage &a, const QImage &b)
{
    QSet<QPair<int, int>> out;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            if (a.pixel(x, y) != b.pixel(x, y))
                out.insert({x, y});
    return out;
}

// The `fill` of the start tag with this id.
QString fillOf(const QString &svg, const QString &id)
{
    const QRegularExpression tag(QStringLiteral("<[A-Za-z][^<>]*\\sid=\"%1\"[^<>]*>").arg(id));
    const QString start = tag.match(svg).captured(0);
    const QRegularExpression fill(QStringLiteral("\\sfill=\"([^\"]*)\""));
    return fill.match(start).captured(1);
}

} // namespace

void TestDrawings::everyDrawingHasTheTwoZones()
{
    // Section 4.2 of home-screen.md: `face` is the front of the body, `wheel` the wheel and its
    // centre button, each once, with a fill of its own and the neutral grey in the file.
    const QRegularExpression colour(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    for (const QString &id : allIds()) {
        const QString svg = svgText(id);
        for (const QString &zone : {QStringLiteral("face"), QStringLiteral("wheel")}) {
            QCOMPARE(svg.count(QStringLiteral("id=\"%1\"").arg(zone)), 1);
            QVERIFY2(colour.match(fillOf(svg, zone)).hasMatch(), qPrintable(id + zone));
        }
    }
    // The ten models share the same neutral grey.
    const QString face = fillOf(svgText(QStringLiteral("classic-6g")), QStringLiteral("face"));
    const QString wheel = fillOf(svgText(QStringLiteral("classic-6g")), QStringLiteral("wheel"));
    for (const QString &id : modelIds()) {
        QCOMPARE(fillOf(svgText(id), QStringLiteral("face")), face);
        QCOMPARE(fillOf(svgText(id), QStringLiteral("wheel")), wheel);
    }
}

void TestDrawings::recolouringTouchesOnlyTheFills()
{
    for (const QString &id : allIds()) {
        const QString svg = svgText(id);
        const QString face = fillOf(svg, QStringLiteral("face"));
        const QString wheel = fillOf(svg, QStringLiteral("wheel"));
        // The colours it already has: nothing changes.
        QCOMPARE(tacetos::recolourDrawing(svg, face, wheel), svg);
        // Others, and back: nothing else was touched.
        QString changed =
            tacetos::recolourDrawing(svg, QStringLiteral("#ff0000"), QStringLiteral("#0000ff"));
        QVERIFY2(changed != svg, qPrintable(id));
        QCOMPARE(fillOf(changed, QStringLiteral("face")), QStringLiteral("#ff0000"));
        QCOMPARE(fillOf(changed, QStringLiteral("wheel")), QStringLiteral("#0000ff"));
        QCOMPARE(tacetos::recolourDrawing(changed, face, wheel), svg);
    }
}

void TestDrawings::recolouringChangesTheZonesOnly()
{
    const QString red = QStringLiteral("#ff0000");
    const QString blue = QStringLiteral("#0000ff");
    for (const QString &id : allIds()) {
        const QString svg = svgText(id);
        const QImage neutral = render(svg, QString(), QString());
        QVERIFY2(!neutral.isNull(), qPrintable(id));
        const auto faceOnly = differences(neutral, render(svg, red, QString()));
        const auto wheelOnly = differences(neutral, render(svg, QString(), blue));
        const auto both = differences(neutral, render(svg, red, blue));
        QVERIFY2(!faceOnly.isEmpty(), qPrintable(id));
        QVERIFY2(!wheelOnly.isEmpty(), qPrintable(id));
        // Each zone has pixels of its own (only the antialiased edge between them is shared),
        // and together they are all that changed.
        auto onlyFace = faceOnly;
        onlyFace.subtract(wheelOnly);
        auto onlyWheel = wheelOnly;
        onlyWheel.subtract(faceOnly);
        QVERIFY2(!onlyFace.isEmpty(), qPrintable(id));
        QVERIFY2(!onlyWheel.isEmpty(), qPrintable(id));
        QVERIFY2(faceOnly.contains({6, 100}) && !wheelOnly.contains({6, 100}), qPrintable(id));
        auto together = faceOnly;
        together.unite(wheelOnly);
        QCOMPARE(both, together);
        // The screen and the corner outside the body are not in a zone.
        const QImage changed = render(svg, red, blue);
        QCOMPARE(changed.pixel(neutral.width() / 2, 40), neutral.pixel(neutral.width() / 2, 40));
        QCOMPARE(qAlpha(changed.pixel(0, 0)), 0);
        // The face really is painted in the colour: the left edge of the body.
        QCOMPARE(QColor(changed.pixel(6, 100)), QColor(red));
    }
}

void TestDrawings::sameTextSameImage()
{
    for (const QString &id : allIds()) {
        const QString svg = svgText(id);
        const QString face = QStringLiteral("#7fb2e5");
        const QString wheel = QStringLiteral("#f2f2f0");
        QCOMPARE(tacetos::recolourDrawing(svg, face, wheel),
                 tacetos::recolourDrawing(svg, face, wheel));
        QCOMPARE(render(svg, face, wheel), render(svg, face, wheel));
    }
}

void TestDrawings::badColoursAndMissingZones()
{
    const QString svg = svgText(QStringLiteral("classic-6g"));
    // Not "#rrggbb": the zone is left as it is.
    for (const char *bad : {"", "red", "#fff", "#12345g", "#ff0000\" onload=\"x", "url(#a)"})
        QCOMPARE(tacetos::recolourDrawing(svg, QString::fromLatin1(bad), QString::fromLatin1(bad)),
                 svg);
    // A drawing without a zone is not an error, and the other zone is still recoloured.
    const QString noWheel =
        QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 10\">"
                       "<rect id=\"face\" width=\"10\" height=\"10\" fill=\"#d9dbde\"/></svg>");
    QCOMPARE(
        tacetos::recolourDrawing(noWheel, QStringLiteral("#112233"), QStringLiteral("#445566")),
        QString(noWheel).replace(QLatin1String("#d9dbde"), QLatin1String("#112233")));
    // An element with no fill gets one.
    const QString noFill =
        QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 10\">"
                       "<rect id=\"face\" width=\"10\" height=\"10\"/></svg>");
    QVERIFY(
        tacetos::recolourDrawing(noFill, QStringLiteral("#112233"), QString())
            .contains(QLatin1String("id=\"face\" width=\"10\" height=\"10\" fill=\"#112233\"/>")));
    // Not a drawing: no image.
    QVERIFY(tacetos::renderDrawing(QStringLiteral("nope"), QString(), QString(), QSize(10, 10))
                .isNull());
}

QTEST_GUILESS_MAIN(TestDrawings)
#include "tst_drawings.moc"
