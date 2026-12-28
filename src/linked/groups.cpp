#include "groups.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace linked
{
QString newId()
{
    return kPrefix + QString::number(QRandomGenerator::system()->generate64(), 16);
}

QList<Group> load(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject()) {
        QFile::remove(file + u".broken"_s);
        QFile::rename(file, file + u".broken"_s);
        return {};
    }
    QList<Group> out;
    for (const QJsonValue &v : doc.object().value("groups"_L1).toArray()) {
        const QJsonObject o = v.toObject();
        Group g;
        g.id = o.value("id"_L1).toString();
        g.name = o.value("name"_L1).toString();
        g.target = o.value("target"_L1).toString();
        g.pinned = o.value("pinned"_L1).toBool();
        for (const QJsonValue &m : o.value("members"_L1).toArray())
            g.members << Member{m.toObject().value("chat"_L1).toString(), m.toObject().value("name"_L1).toString()};
        if (g.id.startsWith(kPrefix) && !g.members.isEmpty())
            out << g;
    }
    return out;
}

bool save(const QString &file, const QList<Group> &groups)
{
    QJsonArray list;
    for (const Group &g : groups) {
        QJsonArray members;
        for (const Member &m : g.members)
            members << QJsonObject{{"chat"_L1, m.chat}, {"name"_L1, m.name}};
        list << QJsonObject{{"id"_L1, g.id}, {"name"_L1, g.name}, {"members"_L1, members},
                            {"target"_L1, g.target}, {"pinned"_L1, g.pinned}};
    }
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(QJsonObject{{"version"_L1, 1}, {"groups"_L1, list}}).toJson());
    return f.commit();
}
}
