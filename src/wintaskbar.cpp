#include "wintaskbar.h"

#include <QFont>
#include <QImage>
#include <QPainter>
#include <QString>
#include <QWindow>

#include <shobjidl.h>
#include <windows.h>

namespace {

// the count in a red disc, 32 px (Windows scales it down to the overlay's 16)
HICON badgeIcon(int n)
{
    QImage img(32, 32, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xda, 0x44, 0x53));
    p.drawEllipse(QRectF(1, 1, 30, 30));
    QFont f;
    f.setBold(true);
    const QString text = n > 99 ? QStringLiteral("99+") : QString::number(n);
    f.setPixelSize(text.size() > 2 ? 12 : text.size() > 1 ? 16 : 20);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(0, 0, 32, 32), Qt::AlignCenter, text);
    p.end();
    return img.toHICON();
}

ITaskbarList3 *taskbar()
{
    static ITaskbarList3 *list = [] {
        ITaskbarList3 *l = nullptr;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList3,
                                    reinterpret_cast<void **>(&l))))
            return static_cast<ITaskbarList3 *>(nullptr);
        if (FAILED(l->HrInit())) {
            l->Release();
            return static_cast<ITaskbarList3 *>(nullptr);
        }
        return l;
    }();
    return list;
}

} // namespace

namespace WinTaskbar {

void setBadge(QWindow *window, int n)
{
    if (!window || !window->isVisible())
        return;
    ITaskbarList3 *list = taskbar();
    if (!list)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (n <= 0) {
        list->SetOverlayIcon(hwnd, nullptr, nullptr);
        return;
    }
    const HICON icon = badgeIcon(n);
    const std::wstring desc = QString::number(n).toStdWString();
    list->SetOverlayIcon(hwnd, icon, desc.c_str());
    DestroyIcon(icon);
}

} // namespace WinTaskbar
