#include "olddaemon.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

Q_DECLARE_LOGGING_CATEGORY(lcBridge)

#ifdef Q_OS_WIN

namespace
{
bool runs(const QString &exe)
{
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof p;
    bool found = false;
    for (BOOL more = Process32FirstW(all, &p); more && !found; more = Process32NextW(all, &p))
        found = QString::fromWCharArray(p.szExeFile).compare(exe, Qt::CaseInsensitive) == 0;
    CloseHandle(all);
    return found;
}
}

void olddaemon::stop(const QString &name)
{
    const QString exe = name + u".exe"_s;
    if (runs(exe)) {
        qCInfo(lcBridge) << "stopping the old" << exe;
        QProcess p;
        p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
        p.start(u"taskkill.exe"_s, {u"/F"_s, u"/IM"_s, exe});
        p.waitForFinished(10000);
        for (int i = 0; i < 50 && runs(exe); ++i)
            QThread::msleep(100);
    }
    // the portable folder's update leaves the old program there
    QFile::remove(QCoreApplication::applicationDirPath() + u'/' + exe);
}

#else

namespace
{
// this user's processes started under that name
QList<pid_t> find(const QString &name)
{
    QList<pid_t> pids;
    const QStringList procs = QDir(u"/proc"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &d : procs) {
        bool ok = false;
        const pid_t pid = pid_t(d.toInt(&ok));
        if (!ok || pid == getpid())
            continue;
        QFile cmd(u"/proc/"_s + d + u"/cmdline"_s);
        if (!cmd.open(QIODevice::ReadOnly) || QFileInfo(cmd).ownerId() != uint(getuid()))
            continue;
        const QByteArray argv0 = cmd.read(4096).split('\0').value(0);
        if (QFileInfo(QString::fromLocal8Bit(argv0)).fileName() == name)
            pids.append(pid);
    }
    return pids;
}
}

void olddaemon::stop(const QString &name)
{
    // turned on for every login by hand, once; its service is gone now
    const QFileInfo wanted(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                           + u"/systemd/user/default.target.wants/"_s + name + u".service"_s);
    if (wanted.isSymLink() && !wanted.exists())
        QFile::remove(wanted.filePath());

    if (find(name).isEmpty())
        return;
    qCInfo(lcBridge) << "stopping the old" << name;
    // (the service first: killed, systemd would start it again)
    if (!QStandardPaths::findExecutable(u"systemctl"_s).isEmpty())
        QProcess::execute(u"systemctl"_s, {u"--user"_s, u"stop"_s, name + u".service"_s});
    QList<pid_t> pids = find(name);
    for (pid_t pid : std::as_const(pids))
        ::kill(pid, SIGTERM);
    // (it closes its databases; that may take the seconds of a slow network)
    for (int i = 0; i < 100 && !pids.isEmpty(); ++i) {
        QThread::msleep(100);
        pids = find(name);
    }
    for (pid_t pid : std::as_const(pids))
        ::kill(pid, SIGKILL);
}

#endif
