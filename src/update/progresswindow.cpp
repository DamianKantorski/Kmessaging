// Plain Win32, drawn by hand: this program has no Qt, and Windows' own moving
// bar needs a manifest of its own.

#include "progresswindow.h"

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>

namespace {

constexpr UINT_PTR kTick = 1;
// the installer has at most 15 minutes; never left behind longer
constexpr ULONGLONG kLongestMs = 16 * 60 * 1000;

struct Look {
    std::wstring title, text;
    HICON icon = nullptr;
    HFONT big = nullptr, small = nullptr;
    bool dark = false;
    int dpi = 96;
    ULONGLONG since = 0;
    int px(int n) const { return MulDiv(n, dpi, 96); }
};
Look g;

bool darkMode()
{
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

void fill(HDC dc, const RECT &r, COLORREF c)
{
    const HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

void paint(HWND w)
{
    PAINTSTRUCT ps;
    const HDC to = BeginPaint(w, &ps);
    RECT all;
    GetClientRect(w, &all);
    // (drawn aside first: no flicker)
    const HDC dc = CreateCompatibleDC(to);
    const HBITMAP map = CreateCompatibleBitmap(to, all.right, all.bottom);
    const HGDIOBJ before = SelectObject(dc, map);
    const COLORREF back = g.dark ? RGB(32, 32, 32) : RGB(243, 243, 243);
    const COLORREF ink = g.dark ? RGB(255, 255, 255) : RGB(26, 26, 26);
    fill(dc, all, back);
    const int gap = g.px(20), side = g.px(48);
    DrawIconEx(dc, gap, gap, g.icon, side, side, 0, nullptr, DI_NORMAL);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    RECT r{gap * 2 + side, gap - g.px(2), all.right - gap, gap + g.px(24)};
    SelectObject(dc, g.big);
    DrawTextW(dc, g.title.c_str(), -1, &r, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    r = {r.left, gap + g.px(26), r.right, all.bottom - g.px(34)};
    SelectObject(dc, g.small);
    DrawTextW(dc, g.text.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    // how far isn't known: a piece that goes along the groove
    const RECT groove{gap, all.bottom - g.px(24), all.right - gap, all.bottom - g.px(20)};
    fill(dc, groove, g.dark ? RGB(70, 70, 70) : RGB(210, 210, 210));
    const int length = groove.right - groove.left, piece = length * 3 / 10;
    const int at = int((GetTickCount64() - g.since) % 1600 * ULONGLONG(length + piece) / 1600) - piece;
    const RECT part{std::max<LONG>(groove.left, groove.left + at), groove.top,
                    std::min<LONG>(groove.right, groove.left + at + piece), groove.bottom};
    if (part.right > part.left)
        fill(dc, part, g.dark ? RGB(76, 194, 255) : RGB(0, 95, 184));
    BitBlt(to, 0, 0, all.right, all.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, before);
    DeleteObject(map);
    DeleteDC(dc);
    EndPaint(w, &ps);
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    switch (m) {
    case WM_PAINT:
        paint(w);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (GetTickCount64() - g.since > kLongestMs)
            DestroyWindow(w);
        else
            InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_CLOSE:
        return 0; // closing it would stop nothing
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, a, b);
}

HFONT font(int points, int weight)
{
    return CreateFontW(-MulDiv(points, g.dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

} // namespace

int kmupdate::showProgress(const std::wstring &version, bool appComesBack)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    const bool polish = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_POLISH;
    const std::wstring name = L"" KMESSAGING_DISPLAY;
    g.title = (polish ? L"Aktualizowanie: " : L"Updating ") + name;
    g.text = polish ? L"Instalowanie wersji " + version + (appComesBack ? L". Aplikacja uruchomi się sama." : L". To potrwa chwilę.")
                    : L"Installing version " + version + (appComesBack ? L". The app will start again by itself." : L". This takes a moment.");
    g.dpi = int(GetDpiForSystem());
    g.dark = darkMode();
    g.since = GetTickCount64();
    const HINSTANCE self = GetModuleHandleW(nullptr);
    const int side = g.px(48);
    g.icon = HICON(LoadImageW(self, L"IDI_ICON1", IMAGE_ICON, side, side, LR_DEFAULTCOLOR));
    g.big = font(12, FW_SEMIBOLD);
    g.small = font(9, FW_NORMAL);

    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = proc;
    c.hInstance = self;
    c.hIcon = g.icon;
    c.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // the arrow
    c.lpszClassName = L"KmessagingUpdateProgress";
    if (!RegisterClassExW(&c))
        return 1;
    const int width = g.px(400), height = g.px(124);
    RECT screen{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &screen, 0);
    const HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_APPWINDOW, c.lpszClassName, g.title.c_str(), WS_POPUP,
                                   (screen.left + screen.right - width) / 2, (screen.top + screen.bottom - height) / 2, width, height,
                                   nullptr, nullptr, self, nullptr);
    if (!w)
        return 1;
    // Windows 11's round corners and shadow; elsewhere it says no, and that is all
    const DWORD round = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(w, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof round);
    ShowWindow(w, SW_SHOWNOACTIVATE);
    SetTimer(w, kTick, 16, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        DispatchMessageW(&msg);
    return 0;
}
