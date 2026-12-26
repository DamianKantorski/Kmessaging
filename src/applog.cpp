#include "applog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include "crashlog.h"
#endif

using namespace Qt::StringLiterals;

namespace
{
constexpr qint64 kMax = 2 * 1024 * 1024;
QMutex s_lock;
QFile *s_file = nullptr;
QtMessageHandler s_before = nullptr;

void open()
{
    if (!s_file->open(QIODevice::WriteOnly | QIODevice::Append))
        return;
    s_file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

// (under s_lock)
void turnOver()
{
    s_file->close();
    const QString old = s_file->fileName() + u".1"_s;
    QFile::remove(old);
    QFile::rename(s_file->fileName(), old);
    open();
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static constexpr const char *kinds[] = {"DBG", "WRN", "ERR", "FTL", "INF"};
    {
        const QMutexLocker l(&s_lock);
        if (s_file->isOpen()) {
            QByteArray line = QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH:mm:ss.zzz "_s).toLatin1();
            line += kinds[qBound(0, int(type), 4)];
            line += ' ';
            if (context.category && qstrcmp(context.category, "default") != 0)
                line += QByteArray(context.category) + ": ";
            line += message.toUtf8() + '\n';
            s_file->write(line);
            s_file->flush();
            if (s_file->size() > kMax)
                turnOver();
        }
    }
    if (s_before)
        s_before(type, context, message);
}
}

QString applog::path()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/kmessaging/" KMESSAGING_EXE ".log"_s;
}

void applog::start()
{
    QString file = path();
#ifdef Q_OS_WIN
    // KMESSAGING_LOG: a file of one's own (or 1: the usual one), and then
    // Session's own (libsession's) messages too
    if (const QString own = qEnvironmentVariable("KMESSAGING_LOG"); !own.isEmpty()) {
        if (own != "1"_L1)
            file = own;
        if (!qEnvironmentVariableIsSet("QT_LOGGING_RULES"))
            qputenv("QT_LOGGING_RULES", "kmessaging.session*.debug=true");
    }
#endif
    const QString folder = QFileInfo(file).absolutePath();
    QDir().mkpath(folder);
#ifndef Q_OS_WIN
    QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#else
    // a crash says why, in the same file
    installCrashLog(file);
#endif
    s_file = new QFile(file);
    open();
    if (s_file->isOpen() && s_file->size() > kMax)
        turnOver();
    s_before = qInstallMessageHandler(handler);
}

QStringList applog::files()
{
    QStringList out;
    const QString now = s_file ? s_file->fileName() : path();
    for (const QString &f : {now + u".1"_s, now}) {
        if (QFile::exists(f))
            out << f;
    }
    return out;
}
