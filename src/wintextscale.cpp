#include "wintextscale.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QWinEventNotifier>

#include <windows.h>

#include <algorithm>

Q_LOGGING_CATEGORY(lcTextScale, "kmessaging.textscale")

namespace {
const wchar_t *const kKey = L"Software\\Microsoft\\Accessibility";

int readFactor()
{
    DWORD value = 100;
    DWORD size = sizeof value;
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"TextScaleFactor", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return 100;
    return std::clamp(int(value), 100, 225);
}
}

WinTextScale::WinTextScale(QObject *parent)
    : QObject(parent)
    , m_base(QGuiApplication::font())
{
    apply();
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_NOTIFY | KEY_READ, &key) != ERROR_SUCCESS)
        return; // never set: 100% for good
    m_key = key;
    m_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_event)
        return;
    m_notifier = new QWinEventNotifier(m_event, this);
    connect(m_notifier, &QWinEventNotifier::activated, this, [this] {
        apply();
        watch();
    });
    watch();
}

WinTextScale::~WinTextScale()
{
    delete m_notifier;
    if (m_event)
        CloseHandle(static_cast<HANDLE>(m_event));
    if (m_key)
        RegCloseKey(static_cast<HKEY>(m_key));
}

// one notice per change: asked again after each
void WinTextScale::watch()
{
    RegNotifyChangeKeyValue(static_cast<HKEY>(m_key), FALSE, REG_NOTIFY_CHANGE_LAST_SET,
                            static_cast<HANDLE>(m_event), TRUE);
}

void WinTextScale::apply()
{
    const int factor = readFactor();
    if (factor == m_factor)
        return; // (100% at start: the system's font as it is)
    m_factor = factor;
    QFont f = m_base;
    if (m_base.pointSizeF() > 0)
        f.setPointSizeF(m_base.pointSizeF() * factor / 100.0);
    else if (m_base.pixelSize() > 0)
        f.setPixelSize(std::max(1, m_base.pixelSize() * factor / 100));
    qCInfo(lcTextScale) << "Windows text size" << factor << "%:" << f.pointSizeF() << "pt";
    QGuiApplication::setFont(f);
}
