// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "findstore.h"

#include "importconstants.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <algorithm>
#include <journal.h>

namespace tacetos::import {

namespace {

QJsonObject entryJson(const ListEntry &entry)
{
    QJsonObject o;
    o.insert(QStringLiteral("title"), entry.title);
    o.insert(QStringLiteral("artists"), QJsonArray::fromStringList(entry.artists));
    o.insert(QStringLiteral("album"), entry.album);
    o.insert(QStringLiteral("durationMs"), double(entry.durationMs));
    o.insert(QStringLiteral("chosen"), entry.chosen);
    o.insert(QStringLiteral("notThis"), QJsonArray::fromStringList(entry.notThis));
    return o;
}

QStringList stringList(const QJsonValue &value)
{
    QStringList out;
    for (const QJsonValue &v : value.toArray())
        out.append(v.toString());
    return out;
}

// Empty when the file can be used, else the reason.
QString parseList(const QByteArray &bytes, FindList *list)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return QStringLiteral("not JSON");
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("format")).toInt() != 1)
        return QStringLiteral("unknown format");
    bool ok = false;
    list->kind = listKindFromName(o.value(QStringLiteral("kind")).toString(), &ok);
    if (!ok || !o.value(QStringLiteral("name")).isString() ||
        !o.value(QStringLiteral("entries")).isArray())
        return QStringLiteral("wrong values");
    list->name = o.value(QStringLiteral("name")).toString();
    list->source = o.value(QStringLiteral("source")).toString();
    list->added = qint64(o.value(QStringLiteral("added")).toDouble());
    list->playlist = o.value(QStringLiteral("playlist")).toString();
    list->playlistSha256 = o.value(QStringLiteral("playlistSha256")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("entries")).toArray()) {
        if (!v.isObject())
            return QStringLiteral("wrong values");
        const QJsonObject e = v.toObject();
        ListEntry entry;
        entry.title = e.value(QStringLiteral("title")).toString();
        entry.artists = stringList(e.value(QStringLiteral("artists")));
        entry.album = e.value(QStringLiteral("album")).toString();
        entry.durationMs = qint64(e.value(QStringLiteral("durationMs")).toDouble());
        entry.chosen = e.value(QStringLiteral("chosen")).toString();
        entry.notThis = stringList(e.value(QStringLiteral("notThis")));
        list->entries.append(entry);
    }
    return {};
}

} // namespace

QString findFolderPath(const QString &dataFolder)
{
    return dataFolder + u'/' + QString(kFindFolder);
}

FindStore::FindStore(const QString &dataFolder, QObject *parent)
    : QObject(parent), m_dataFolder(dataFolder)
{
}

QString FindStore::filePath(const QString &id) const
{
    return findFolderPath(m_dataFolder) + u'/' + id + QLatin1String(".json");
}

void FindStore::read()
{
    m_lists.clear();
    const QStringList files =
        QDir(findFolderPath(m_dataFolder)).entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString &file : files) {
        FindList list;
        list.id = file.chopped(5);
        QFile f(findFolderPath(m_dataFolder) + u'/' + file);
        QString error;
        if (!f.open(QIODevice::ReadOnly))
            error = QStringLiteral("not readable");
        else
            error = parseList(f.readAll(), &list);
        if (!error.isEmpty()) {
            list = FindList();
            list.id = file.chopped(5);
            list.readable = false;
            list.error = error;
            emit logLine(journal::Level::Warning,
                         QStringLiteral("find list cannot be read: %1").arg(error));
        }
        m_lists.append(list);
    }
    std::stable_sort(m_lists.begin(), m_lists.end(), [](const FindList &a, const FindList &b) {
        return a.added != b.added ? a.added < b.added : a.id < b.id;
    });
}

const FindList *FindStore::list(const QString &id) const
{
    for (const FindList &list : m_lists) {
        if (list.id == id)
            return &list;
    }
    return nullptr;
}

bool FindStore::hasSame(const ParsedList &parsed) const
{
    for (const FindList &list : m_lists) {
        if (!list.readable || list.name != parsed.name ||
            list.entries.size() != parsed.entries.size())
            continue;
        bool same = true;
        for (qsizetype i = 0; same && i < list.entries.size(); ++i)
            same = list.entries.at(i).sameTrack(parsed.entries.at(i));
        if (same)
            return true;
    }
    return false;
}

bool FindStore::save(const FindList &list)
{
    QJsonObject o;
    o.insert(QStringLiteral("format"), 1);
    o.insert(QStringLiteral("name"), list.name);
    o.insert(QStringLiteral("source"), list.source);
    o.insert(QStringLiteral("kind"), listKindName(list.kind));
    o.insert(QStringLiteral("added"), double(list.added));
    o.insert(QStringLiteral("playlist"), list.playlist);
    o.insert(QStringLiteral("playlistSha256"), list.playlistSha256);
    QJsonArray entries;
    for (const ListEntry &entry : list.entries)
        entries.append(entryJson(entry));
    o.insert(QStringLiteral("entries"), entries);

    if (!QDir().mkpath(findFolderPath(m_dataFolder))) {
        m_error = QStringLiteral("cannot make the folder of the lists");
        return false;
    }
    QSaveFile file(filePath(list.id));
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        m_error = file.errorString();
        return false;
    }
    return true;
}

QStringList FindStore::add(const QList<ParsedList> &lists)
{
    QStringList ids;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const ParsedList &parsed : lists) {
        FindList list;
        do {
            list.id = QStringLiteral("%1").arg(QRandomGenerator::system()->generate64(), 16, 16,
                                               QLatin1Char('0'));
        } while (QFile::exists(filePath(list.id)));
        list.name = parsed.name;
        list.source = parsed.source;
        list.kind = parsed.kind;
        list.added = now;
        list.entries = parsed.entries;
        if (!save(list))
            return {};
        m_lists.append(list);
        ids.append(list.id);
        emit logLine(journal::Level::Info, QStringLiteral("find list added: %1 entries, %2")
                                               .arg(list.entries.size())
                                               .arg(listKindName(list.kind)));
    }
    emit changed();
    return ids;
}

FindList *FindStore::editable(const QString &id, int entry)
{
    for (FindList &list : m_lists) {
        if (list.id != id)
            continue;
        if (!list.readable)
            return nullptr;
        if (entry >= list.entries.size() || (entry < 0 && entry != -1))
            return nullptr;
        return &list;
    }
    return nullptr;
}

bool FindStore::rename(const QString &id, const QString &name)
{
    FindList *list = editable(id);
    const QString trimmed = name.trimmed();
    if (!list || trimmed.isEmpty())
        return false;
    const QString old = list->name;
    list->name = trimmed;
    if (!save(*list)) {
        list->name = old;
        return false;
    }
    emit changed();
    return true;
}

bool FindStore::remove(const QString &id)
{
    for (qsizetype i = 0; i < m_lists.size(); ++i) {
        if (m_lists.at(i).id != id)
            continue;
        if (!QFile::remove(filePath(id))) {
            m_error = QStringLiteral("cannot delete the file");
            return false;
        }
        m_lists.removeAt(i);
        emit changed();
        return true;
    }
    return false;
}

bool FindStore::choose(const QString &id, int entry, const QString &path)
{
    FindList *list = editable(id, entry);
    if (!list || entry < 0)
        return false;
    ListEntry &e = list->entries[entry];
    const ListEntry before = e;
    e.chosen = path;
    e.notThis.removeAll(path);
    if (!save(*list)) {
        e = before;
        return false;
    }
    emit changed();
    return true;
}

bool FindStore::notThis(const QString &id, int entry, const QString &path)
{
    FindList *list = editable(id, entry);
    if (!list || entry < 0)
        return false;
    ListEntry &e = list->entries[entry];
    const ListEntry before = e;
    if (!e.notThis.contains(path))
        e.notThis.append(path);
    if (e.chosen == path)
        e.chosen.clear();
    if (!save(*list)) {
        e = before;
        return false;
    }
    emit changed();
    return true;
}

bool FindStore::undoChoice(const QString &id, int entry)
{
    FindList *list = editable(id, entry);
    if (!list || entry < 0)
        return false;
    ListEntry &e = list->entries[entry];
    const QString before = e.chosen;
    e.chosen.clear();
    if (!save(*list)) {
        e.chosen = before;
        return false;
    }
    emit changed();
    return true;
}

bool FindStore::setPlaylist(const QString &id, const QString &playlist, const QString &sha256)
{
    FindList *list = editable(id);
    if (!list)
        return false;
    const FindList before = *list;
    list->playlist = playlist;
    list->playlistSha256 = sha256;
    if (!save(*list)) {
        *list = before;
        return false;
    }
    emit changed();
    return true;
}

void connectToJournal(FindStore *store, journal::Journal *journal)
{
    QObject::connect(store, &FindStore::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::import
