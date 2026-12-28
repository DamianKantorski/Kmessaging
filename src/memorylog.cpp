#include "memorylog.h"

#include "bridge/bridge.h"
#include "linked/linkedchats.h"
#include "session/session.h"
#include "telegram/telegram.h"
#include "view.h"

#include <QFile>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QTimer>

#if defined(__GLIBC__)
#include <malloc.h>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
// after windows.h
#include <psapi.h>
#endif

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcMemory, "kmessaging.memory", QtInfoMsg)

namespace
{
QString process()
{
    QString out;
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX c{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&c), sizeof c))
        out = u"private %1 MB"_s.arg(c.PrivateUsage >> 20);
#else
    QFile f(u"/proc/self/smaps_rollup"_s);
    if (f.open(QIODevice::ReadOnly)) {
        // (what the system has put away in the swap is still the app's)
        qint64 kb = 0, swap = 0;
        const auto lines = f.readAll().split('\n');
        for (const QByteArray &l : lines) {
            const qint64 n = l.mid(l.indexOf(':') + 1).simplified().split(' ').value(0).toLongLong();
            if (l.startsWith("Private_Dirty:"))
                kb = n;
            else if (l.startsWith("Swap:"))
                swap = n;
        }
        out = u"private %1 MB (%2 MB of it swapped)"_s.arg((kb + swap) / 1024).arg(swap / 1024);
    }
#endif
#ifdef __GLIBC__
    // in use, and freed but still ours (between pieces in use)
    const struct mallinfo2 m = mallinfo2();
    out += u", heap %1 MB in use + %2 MB free"_s.arg((m.uordblks + m.hblkhd) >> 20).arg(m.fordblks >> 20);
#endif
    return out;
}

// the interface: its objects, and the rows its lists hold
QString objects(QQmlApplicationEngine *engine)
{
    QList<QObject *> todo = engine->rootObjects();
    const auto windows = QGuiApplication::allWindows();
    for (QWindow *w : windows)
        todo.append(w);
    QSet<QObject *> seen;
    int views = 0;
    qsizetype rows = 0;
    while (!todo.isEmpty()) {
        QObject *o = todo.takeLast();
        if (!o || seen.contains(o))
            continue;
        seen.insert(o);
        todo.append(o->children());
        if (const auto *item = qobject_cast<QQuickItem *>(o)) {
            const auto children = item->childItems();
            for (QQuickItem *c : children)
                todo.append(c);
        } else if (const auto *w = qobject_cast<QQuickWindow *>(o)) {
            todo.append(w->contentItem());
        } else if (const auto *v = qobject_cast<View *>(o)) {
            ++views;
            rows += v->count();
        }
    }
    return u"interface: %1 objects, %2 views, %3 rows"_s.arg(seen.size()).arg(views).arg(rows);
}

void say(QQmlApplicationEngine *engine)
{
    QStringList parts{process(), objects(engine)};
    const auto add = [&parts](const Service *s) {
        if (!s)
            return;
        if (const QString c = s->memoryCounts(); !c.isEmpty())
            parts.append(s->serviceName() + u": "_s + c);
    };
    add(TelegramClient::instance());
    add(SessionClient::instance());
    if (const auto *b = Bridges::instance()) {
        const auto clients = b->clients();
        for (const BridgeClient *c : clients)
            add(c);
    }
    qCInfo(lcMemory).noquote() << parts.join(u"; "_s);
}
}

void memorylog::start(QQmlApplicationEngine *engine)
{
    auto *timer = new QTimer(engine);
    timer->setInterval(10 * 60 * 1000);
    QObject::connect(timer, &QTimer::timeout, engine, [engine] { say(engine); });
    timer->start();
    QTimer::singleShot(60 * 1000, engine, [engine] { say(engine); });
}
