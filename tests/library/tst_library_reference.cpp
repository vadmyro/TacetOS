// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The reference test of docs/specs/library-rules.md section 13: the sort of the 30 files of
// the fake library gives the tree of `reference-device-tree.txt` and the files of
// `reference-left-in-inbox.txt`, except for the lines of `reference-fixes.tsv`. Each line
// of that file is one difference, and belongs to a quirk of section 13 that TacetOS fixes.
// Everything is made in a QTemporaryDir, never in a real music folder.

#include "cache.h"
#include "sorting.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

using namespace tacetos::library;

namespace {

constexpr int kSkipExitCode = 77;

// The four folders the sync copies (section 12): the tree of the device is made of them.
const QStringList kSyncedFolders = {QStringLiteral("Music"), QStringLiteral("Podcasts"),
                                    QStringLiteral("Audiobooks"), QStringLiteral("Playlists")};

QStringList readLines(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList lines;
    for (const QString &line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
        QString clean = line;
        if (clean.endsWith(QLatin1Char('\r')))
            clean.chop(1);
        if (!clean.isEmpty())
            lines.append(clean.normalized(QString::NormalizationForm_C));
    }
    return lines;
}

// The order of `LC_ALL=C sort` on the names: by the bytes of their UTF-8.
void sortByBytes(QStringList &lines)
{
    std::sort(lines.begin(), lines.end(),
              [](const QString &a, const QString &b) { return a.toUtf8() < b.toUtf8(); });
}

// Every path under `base` (folders end with `/`), relative to `base`.
QStringList listTree(const QString &base)
{
    QStringList lines;
    QDirIterator it(base, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden,
                    QDirIterator::Subdirectories);
    const QDir dir(base);
    while (it.hasNext()) {
        const QString path = it.next();
        QString relative = dir.relativeFilePath(path).normalized(QString::NormalizationForm_C);
        if (QFileInfo(path).isDir())
            relative += QLatin1Char('/');
        lines.append(relative);
    }
    sortByBytes(lines);
    return lines;
}

// The lines only in `expected` (`-`) and only in `actual` (`+`), one per line of text.
QString differences(const QStringList &expected, const QStringList &actual)
{
    QStringList out;
    for (const QString &line : expected) {
        if (!actual.contains(line))
            out.append(QStringLiteral("- ") + line);
    }
    for (const QString &line : actual) {
        if (!expected.contains(line))
            out.append(QStringLiteral("+ ") + line);
    }
    return out.join(QLatin1Char('\n'));
}

struct Fix
{
    QString list;      // `device` or `inbox`
    QString reference; // the line of the reference that is not kept, empty when there is none
    QString tacetos;   // the line that takes its place, empty when the line only goes away
    QString quirk;     // `Q1` to `Q22`
};

// The quirks of section 13 that TacetOS fixes, read from the table of the spec.
QStringList fixedQuirks(const QString &spec)
{
    QStringList quirks;
    const QRegularExpression row(QStringLiteral(R"(^\|\s*(Q\d+)\s*\|.*\|\s*Fix\b)"));
    for (const QString &line : readLines(spec)) {
        const auto match = row.match(line);
        if (match.hasMatch())
            quirks.append(match.captured(1));
    }
    return quirks;
}

} // namespace

class TestLibraryReference : public QObject
{
    Q_OBJECT

public:
    bool skipped() const { return m_skipped; }

private:
    QTemporaryDir m_generated;
    QTemporaryDir m_dir;
    bool m_skipped = false;

    QString fixture(const QString &name) const
    {
        return QStringLiteral(TACETOS_FIXTURES_DIR "/") + name;
    }

    QList<Fix> readFixes() const
    {
        QList<Fix> fixes;
        for (const QString &line : readLines(fixture(QStringLiteral("reference-fixes.tsv")))) {
            if (line.startsWith(QLatin1Char('#')))
                continue;
            const QStringList fields = line.split(QLatin1Char('\t'));
            if (fields.size() != 4) {
                QTest::qFail(qPrintable("bad line in reference-fixes.tsv: " + line), __FILE__,
                             __LINE__);
                return {};
            }
            fixes.append({fields.at(0), fields.at(1), fields.at(2), fields.at(3)});
        }
        return fixes;
    }

    // The reference list with the fixes of `list` applied: the lines of `reference` go, the
    // lines of `tacetos` come in. A fix that does not fit the reference is an error.
    QStringList withFixes(const QString &list, QStringList reference, const QList<Fix> &fixes)
    {
        for (const Fix &fix : fixes) {
            if (fix.list != list)
                continue;
            if (!fix.reference.isEmpty() && !reference.removeOne(fix.reference))
                QTest::qFail(qPrintable("not in the reference: " + fix.reference), __FILE__,
                             __LINE__);
            if (!fix.tacetos.isEmpty())
                reference.append(fix.tacetos);
        }
        sortByBytes(reference);
        return reference;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_generated.isValid());
        QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
        if (python.isEmpty())
            python = QStandardPaths::findExecutable(QStringLiteral("python"));
        if (python.isEmpty()) {
            m_skipped = true;
            QSKIP("python3 is needed to write the fixtures");
        }
        // The generator ends with 1, not 77, when ffmpeg is missing: look for it here.
        if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty()) {
            m_skipped = true;
            QSKIP("ffmpeg is needed to write the fixtures");
        }
        QProcess generator;
        generator.start(python,
                        {fixture(QStringLiteral("make_fake_library.py")), m_generated.path()});
        QVERIFY(generator.waitForFinished(180000));
        if (generator.exitCode() == kSkipExitCode) {
            m_skipped = true;
            QSKIP("ffmpeg is needed to write the fixtures");
        }
        QVERIFY2(generator.exitCode() == 0, generator.readAllStandardError().constData());
    }

    // The fixes file itself: four fields a line, a quirk TacetOS fixes, no line twice.
    void fixesAreQuirks()
    {
        const QStringList fixed =
            fixedQuirks(QStringLiteral(TACETOS_SPECS_DIR "/library-rules.md"));
        QVERIFY(!fixed.isEmpty());
        const QList<Fix> fixes = readFixes();
        QStringList seen;
        for (const Fix &fix : fixes) {
            QVERIFY2(fix.list == QLatin1String("device") || fix.list == QLatin1String("inbox"),
                     qPrintable(fix.list));
            QVERIFY2(!fix.reference.isEmpty() || !fix.tacetos.isEmpty(),
                     "a fix with no line at all");
            QVERIFY2(fixed.contains(fix.quirk),
                     qPrintable(fix.quirk + " is not a quirk marked Fix in section 13"));
            const QString key =
                fix.list + QLatin1Char('\t') + fix.reference + QLatin1Char('\t') + fix.tacetos;
            QVERIFY2(!seen.contains(key), qPrintable("twice: " + key));
            seen.append(key);
        }
    }

    void sortGivesTheReference()
    {
        QVERIFY(m_dir.isValid());
        const QString root = m_dir.filePath(QStringLiteral("library"));
        const QString inbox = root + QStringLiteral("/To Add");
        QVERIFY(QDir().mkpath(inbox));

        // The generated folder holds the 30 files and `manifest.tsv`, which is not music.
        QDirIterator files(m_generated.path(), QDir::Files, QDirIterator::Subdirectories);
        const QDir generated(m_generated.path());
        int copied = 0;
        while (files.hasNext()) {
            const QString relative = generated.relativeFilePath(files.next());
            if (relative == QLatin1String("manifest.tsv"))
                continue;
            const QString target = QDir(inbox).filePath(relative);
            QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath()));
            QVERIFY(QFile::copy(generated.filePath(relative), target));
            ++copied;
        }
        QCOMPARE(copied, 30);
        QVERIFY(QFile::copy(fixture(QStringLiteral("artists.tsv")), root + "/Artists.tsv"));

        LibraryCache cache;
        QVERIFY(
            cache.openWriter(m_dir.filePath(QStringLiteral("data/library/cache.sqlite")), root));
        const SortReport report = runSort(root, cache);
        QVERIFY2(!report.refused(), qPrintable(report.refusal + ": " + report.problem));
        QCOMPARE(report.failed, 0);

        // The tree of the device: what the sync would copy, as the reference script left it.
        QStringList device;
        for (const QString &folder : kSyncedFolders) {
            if (!QFileInfo(root + QLatin1Char('/') + folder).isDir())
                continue;
            device.append(folder + QLatin1Char('/'));
            for (const QString &line : listTree(root + QLatin1Char('/') + folder))
                device.append(folder + QLatin1Char('/') + line);
        }
        sortByBytes(device);

        QStringList left;
        for (const QString &line : listTree(inbox)) {
            if (!line.endsWith(QLatin1Char('/')))
                left.append(line);
        }

        const QList<Fix> fixes = readFixes();
        const QStringList expectedDevice =
            withFixes(QStringLiteral("device"),
                      readLines(fixture(QStringLiteral("reference-device-tree.txt"))), fixes);
        const QStringList expectedLeft =
            withFixes(QStringLiteral("inbox"),
                      readLines(fixture(QStringLiteral("reference-left-in-inbox.txt"))), fixes);

        const QString deviceDiff = differences(expectedDevice, device);
        QVERIFY2(deviceDiff.isEmpty(), qPrintable("device tree:\n" + deviceDiff));
        const QString leftDiff = differences(expectedLeft, left);
        QVERIFY2(leftDiff.isEmpty(), qPrintable("left in the inbox:\n" + leftDiff));
    }
};

// The same as QTEST_GUILESS_MAIN, with the exit code 77 CTest reads as "skipped" when the
// fixtures cannot be written.
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    TestLibraryReference test;
    const int result = QTest::qExec(&test, argc, argv);
    return result == 0 && test.skipped() ? kSkipExitCode : result;
}

#include "tst_library_reference.moc"
