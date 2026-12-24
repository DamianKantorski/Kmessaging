#include "privatefiles.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(lcPrivate, "kmessaging.privatefiles")

using namespace Qt::StringLiterals;

QStringList privatefiles::folders()
{
    return {QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
            // QSettings("kmessaging", ...)
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kmessaging"_s};
}

bool privatefiles::protect(const QStringList &folders)
{
#ifdef Q_OS_WIN
    Q_UNUSED(folders)
    return true;
#else
    bool ok = true;
    for (const QString &dir : folders) {
        if (!QDir().mkpath(dir)
            || !QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
            qCWarning(lcPrivate) << "could not make private:" << dir;
            ok = false;
        }
    }
    return ok;
#endif
}
