#include "crashreport.h"

#include "crashwatch.h"
#include "updater.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

CrashReport::CrashReport(QObject *parent)
    : QObject(parent)
{
    crashwatch::setSeen();
    QFile f(crashwatch::seenFile());
    // (Go writes out every goroutine when its own runtime is at fault)
    if (f.open(QIODevice::ReadOnly))
        m_text = QString::fromUtf8(f.read(256 * 1024)).remove(u'\r').trimmed();
}

bool CrashReport::inBridge() const
{
    static const QRegularExpression go(u"^goroutine \\d+"_s, QRegularExpression::MultilineOption);
    return m_text.contains(go);
}

bool CrashReport::alone() const
{
    return crashwatch::isWindow();
}

void CrashReport::startAgain() const
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    Updater::startAfterExit(appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage);
    QCoreApplication::quit();
}
