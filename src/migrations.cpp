#include "migrations.h"

#include "dbcopies.h"
#include "session/session.h"
#include "telegram/telegram.h"

#include <QSettings>

using namespace Qt::StringLiterals;

namespace {
QSettings store()
{
    return QSettings(u"kmessaging"_s, u"settings"_s);
}

QList<dbcopies::Database> databases()
{
    QList<dbcopies::Database> all;
    if (TelegramClient *t = TelegramClient::instance())
        all << t->database();
    if (SessionClient *s = SessionClient::instance(); s && s->available())
        all << s->database();
    return all;
}
}

bool Migrations::asks()
{
    return store().value(u"askBeforeMigration"_s, false).toBool();
}

void Migrations::setAsk(bool on)
{
    if (asks() == on)
        return;
    store().setValue(u"askBeforeMigration"_s, on);
    Q_EMIT askChanged();
}

void Migrations::refresh()
{
    qint64 n = 0;
    for (const dbcopies::Database &db : databases())
        n += dbcopies::copiesSize(db);
    if (n == m_bytes)
        return;
    m_bytes = n;
    Q_EMIT copiesChanged();
}

void Migrations::removeCopies()
{
    for (const dbcopies::Database &db : databases())
        dbcopies::removeCopies(db);
    refresh();
}
