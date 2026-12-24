#include "privatefiles.h"

#include "accountdirs.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(lcPrivate, "kmessaging.privatefiles")

using namespace Qt::StringLiterals;

QStringList privatefiles::folders()
{
    QStringList all{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), accountdirs::data(),
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
            // QSettings("kmessaging", ...)
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kmessaging"_s};
    all.removeDuplicates(); // the stable flavour's accounts are in the first
    return all;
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
