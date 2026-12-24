// kmessaging-weblogin on Windows: WebView2 (Edge's engine, part of Windows
// 11 and of an updated 10), the cookies from its ICoreWebView2CookieManager.
// Qt has no WebEngine for MinGW, which the app is built with. See request.h.
//
// WebView2Loader.dll (Microsoft's, BSD licence) lies beside this program and
// finds the runtime. The profile is InPrivate, in a folder made for this one
// run and deleted after it.

#include "request.h"

#include <windows.h>
#include <WebView2.h>
#include <io.h>
#include <fcntl.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <new>

using namespace weblogin;
namespace fs = std::filesystem;

namespace {

// the interfaces asked for by id (the header gives MinGW no __uuidof)
constexpr IID kView2 = {0x9E8F0CF8, 0xE670, 0x4B5E, {0xB2, 0xBC, 0x73, 0xE0, 0x61, 0xE3, 0x18, 0x4C}};
constexpr IID kSettings2 = {0xee9a0f68, 0xf46c, 0x4e32, {0xac, 0x23, 0xef, 0x8c, 0xac, 0x22, 0x4d, 0x2a}};
constexpr IID kEnvironment10 = {0xee0eb9df, 0x6f12, 0x46ce, {0xb5, 0x3f, 0x3f, 0x47, 0xb9, 0xc9, 0x28, 0xe0}};
constexpr IID kEnvironmentDone = {0x4e8a3389, 0xc9d8, 0x4bd2, {0xb6, 0xb5, 0x12, 0x4f, 0xee, 0x6c, 0xc1, 0x4d}};
constexpr IID kControllerDone = {0x6c4819f3, 0xc9b7, 0x4260, {0x81, 0x27, 0xc9, 0xf5, 0xbd, 0xe7, 0xf6, 0x8c}};
constexpr IID kCookiesDone = {0x5a4f5069, 0x5c15, 0x47c3, {0x86, 0x46, 0xf4, 0xde, 0x1c, 0x11, 0x66, 0x70}};
constexpr IID kNewWindow = {0xd4c185fe, 0xc81c, 0x4989, {0x97, 0xaf, 0x2d, 0x3f, 0xa7, 0xab, 0x56, 0x51}};
constexpr IID kUnknown = {0x00000000, 0x0000, 0x0000, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};

std::wstring wide(const std::string &s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string narrow(const wchar_t *w)
{
    if (!w || !*w)
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    s.pop_back();
    return s;
}

// a string the runtime allocated, freed here
std::string taken(LPWSTR w)
{
    const std::string s = narrow(w);
    CoTaskMemFree(w);
    return s;
}

std::string hex(HRESULT hr)
{
    char b[16];
    std::snprintf(b, sizeof b, "0x%08lx", static_cast<unsigned long>(hr));
    return b;
}

template<class T>
struct Ref
{
    T *p = nullptr;
    Ref() = default;
    Ref(const Ref &) = delete;
    Ref &operator=(const Ref &) = delete;
    ~Ref() { reset(); }
    void reset(T *n = nullptr)
    {
        T *old = p;
        p = n;
        if (old)
            old->Release();
    }
    T *operator->() const { return p; }
    explicit operator bool() const { return p; }
    T **out()
    {
        reset();
        return &p;
    }
    void **outVoid() { return reinterpret_cast<void **>(out()); }
};

// one of the runtime's callback interfaces around a function
template<class Interface, class... Args>
class Handler final : public Interface
{
public:
    Handler(const IID &iid, std::function<HRESULT(Args...)> fn) : m_iid(iid), m_fn(std::move(fn)) { }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override
    {
        if (!IsEqualGUID(riid, kUnknown) && !IsEqualGUID(riid, m_iid)) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG n = --m_refs;
        if (n == 0)
            delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override { return m_fn(args...); }

private:
    const IID m_iid;
    std::function<HRESULT(Args...)> m_fn;
    std::atomic<ULONG> m_refs{1};
};

using EnvironmentDone = Handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment *>;
using ControllerDone = Handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller *>;
using CookiesDone = Handler<ICoreWebView2GetCookiesCompletedHandler, HRESULT, ICoreWebView2CookieList *>;
using NewWindow = Handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>;

struct Window
{
    Request req;
    HWND hwnd = nullptr;
    Ref<ICoreWebView2Environment> env;
    Ref<ICoreWebView2Controller> controller;
    Ref<ICoreWebView2> view;
    Ref<ICoreWebView2CookieManager> cookies;
    std::string shownHost;
    bool asking = false;
    bool before = false;
    bool finished = false;
    int code = 0;

    void fail(const std::string &code_, const std::string &message)
    {
        if (finished)
            return;
        finished = true;
        code = 1;
        writeError(code_, message);
        DestroyWindow(hwnd);
    }

    void fit()
    {
        if (controller) {
            RECT r;
            GetClientRect(hwnd, &r);
            controller->put_Bounds(r);
            // (its zoom is on top of the display's scaling)
            controller->put_ZoomFactor(zoomFor(double(r.right) * 96 / GetDpiForWindow(hwnd)));
        }
    }

    void onEnvironment(HRESULT hr, ICoreWebView2Environment *e)
    {
        if (finished)
            return;
        if (FAILED(hr) || !e)
            return fail("failed", "WebView2 environment: " + hex(hr));
        e->AddRef();
        env.reset(e);
        auto *done = new ControllerDone(kControllerDone, [this](HRESULT r, ICoreWebView2Controller *c) {
            onController(r, c);
            return S_OK;
        });
        // InPrivate, where the runtime has it (since 2022)
        Ref<ICoreWebView2Environment10> env10;
        Ref<ICoreWebView2ControllerOptions> options;
        if (SUCCEEDED(e->QueryInterface(kEnvironment10, env10.outVoid())) && env10
            && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(options.out())) && options) {
            options->put_IsInPrivateModeEnabled(TRUE);
            hr = env10->CreateCoreWebView2ControllerWithOptions(hwnd, options.p, done);
        } else {
            hr = e->CreateCoreWebView2Controller(hwnd, done);
        }
        done->Release();
        if (FAILED(hr))
            fail("failed", "WebView2 controller: " + hex(hr));
    }

    void onController(HRESULT hr, ICoreWebView2Controller *c)
    {
        if (finished)
            return;
        if (FAILED(hr) || !c)
            return fail("failed", "WebView2 controller: " + hex(hr));
        c->AddRef();
        controller.reset(c);
        if (FAILED(c->get_CoreWebView2(view.out())) || !view)
            return fail("failed", "WebView2 view");
        Ref<ICoreWebView2_2> view2;
        if (FAILED(view->QueryInterface(kView2, view2.outVoid())) || !view2
            || FAILED(view2->get_CookieManager(cookies.out())) || !cookies)
            return fail("no-webview", "the WebView2 Runtime is too old");

        Ref<ICoreWebView2Settings> settings;
        if (SUCCEEDED(view->get_Settings(settings.out())) && settings) {
            settings->put_AreDevToolsEnabled(FALSE);
            // the bridge goes on with the session as this browser
            Ref<ICoreWebView2Settings2> settings2;
            if (!req.agent.empty() && SUCCEEDED(settings->QueryInterface(kSettings2, settings2.outVoid())) && settings2)
                settings2->put_UserAgent(wide(req.agent).c_str());
        }
        // a link for a new window opens here: there is only this one
        auto *opened = new NewWindow(kNewWindow, [](ICoreWebView2 *v, ICoreWebView2NewWindowRequestedEventArgs *a) {
            LPWSTR uri = nullptr;
            if (SUCCEEDED(a->get_Uri(&uri)) && uri) {
                v->Navigate(uri);
                CoTaskMemFree(uri);
            }
            a->put_Handled(TRUE);
            return S_OK;
        });
        EventRegistrationToken token{};
        view->add_NewWindowRequested(opened, &token);
        opened->Release();

        for (const Initial &i : req.initial) {
            Ref<ICoreWebView2Cookie> cookie;
            if (SUCCEEDED(cookies->CreateCookie(wide(i.name).c_str(), wide(i.value).c_str(), wide(i.domain).c_str(),
                                                wide(i.path).c_str(), cookie.out()))
                && cookie) {
                cookie->put_IsSecure(TRUE);
                cookies->AddOrUpdateCookie(cookie.p);
            }
        }
        // WebView2 runs these in every frame, before the page's own scripts
        std::string script;
        if (!req.startScript.empty())
            script += "{\n" + req.startScript + "\n}\n";
        if (!req.readyScript.empty())
            script += "document.addEventListener(\"DOMContentLoaded\", () => {\n" + req.readyScript + "\n});\n";
        if (!script.empty())
            view->AddScriptToExecuteOnDocumentCreated(wide("if (window.top === window) {\n" + script + "}").c_str(), nullptr);
        fit();
        controller->put_IsVisible(TRUE);
        view->Navigate(wide(req.url).c_str());
        controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        SetTimer(hwnd, 1, 700, nullptr);
    }

    // logged in: the address the bridge waits for, with every cookie it
    // needs, twice in a row (the last ones come with the page)
    void poll()
    {
        if (!view || finished)
            return;
        LPWSTR source = nullptr;
        if (FAILED(view->get_Source(&source)))
            return;
        const std::string url = taken(source);
        // whose page it is, always in sight: there is no address bar
        const std::string host = hostOf(url);
        if (host != shownHost) {
            shownHost = host;
            SetWindowTextW(hwnd, wide(host.empty() ? req.title : "https://" + host + " \xE2\x80\x94 " + req.title).c_str());
        }
        if (!urlMatches(req, url)) {
            before = false;
            return;
        }
        if (asking)
            return;
        asking = true;
        auto *done = new CookiesDone(kCookiesDone, [this](HRESULT hr, ICoreWebView2CookieList *list) {
            asking = false;
            if (!finished && SUCCEEDED(hr) && list)
                onCookies(list);
            return S_OK;
        });
        if (FAILED(cookies->GetCookies(wide(url).c_str(), done)))
            asking = false;
        done->Release();
    }

    void onCookies(ICoreWebView2CookieList *list)
    {
        Found found;
        UINT n = 0;
        list->get_Count(&n);
        for (UINT i = 0; i < n; ++i) {
            Ref<ICoreWebView2Cookie> c;
            LPWSTR name = nullptr, value = nullptr, domain = nullptr;
            if (FAILED(list->GetValueAtIndex(i, c.out())) || !c)
                continue;
            c->get_Name(&name);
            c->get_Value(&value);
            c->get_Domain(&domain);
            const std::string nm = taken(name), val = taken(value), dom = taken(domain);
            for (const Wanted &w : req.cookies) {
                if (w.name == nm && within(dom, w.domain))
                    found[nm] = val;
            }
        }
        const bool now = complete(req, found);
        if (now && before) {
            finished = true;
            writeDone(req, found);
            DestroyWindow(hwnd);
            return;
        }
        before = now;
    }

    void close()
    {
        KillTimer(hwnd, 1);
        if (!finished) {
            finished = true;
            writeCancel();
        }
        if (controller)
            controller->Close();
        cookies.reset();
        view.reset();
        controller.reset();
        env.reset();
    }
};

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto *w = reinterpret_cast<Window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_SIZE:
        if (w)
            w->fit();
        return 0;
    case WM_MOVE:
        if (w && w->controller)
            w->controller->NotifyParentWindowPositionChanged();
        break;
    case WM_SETFOCUS:
        if (w && w->controller)
            w->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case WM_DPICHANGED: {
        const auto *r = reinterpret_cast<const RECT *>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_TIMER:
        if (w)
            w->poll();
        return 0;
    case WM_DESTROY:
        if (w)
            w->close();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

fs::path ownFolder()
{
    std::wstring buf(32768, L'\0');
    buf.resize(GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size())));
    return fs::path(buf).parent_path();
}

// (not only what this program's name starts with: a folder of this run)
fs::path freshFolder()
{
    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path(ec);
    if (ec)
        return {};
    GUID g;
    if (FAILED(CoCreateGuid(&g)))
        return {};
    wchar_t name[64];
    std::swprintf(name, 64, L"kmessaging-weblogin-%08lx%04x%04x", g.Data1, g.Data2, g.Data3);
    const fs::path dir = tmp / name;
    return fs::create_directory(dir, ec) ? dir : fs::path();
}

int run(HINSTANCE instance)
{
    const Request req = readRequest(std::cin);
    if (!req.valid()) {
        writeError("failed", "bad request");
        return 2;
    }

    // by its full path: this folder's, no other
    const HMODULE loader = LoadLibraryExW((ownFolder() / L"WebView2Loader.dll").c_str(), nullptr, 0);
    using Version = HRESULT(STDAPICALLTYPE *)(PCWSTR, LPWSTR *);
    using Create = HRESULT(STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *,
                                             ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
    const auto version = loader ? reinterpret_cast<Version>(reinterpret_cast<void *>(
                                      GetProcAddress(loader, "GetAvailableCoreWebView2BrowserVersionString")))
                                : nullptr;
    const auto create = loader ? reinterpret_cast<Create>(reinterpret_cast<void *>(
                                     GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions")))
                               : nullptr;
    if (!version || !create) {
        writeError("failed", "WebView2Loader.dll is missing");
        return 1;
    }
    LPWSTR installed = nullptr;
    if (FAILED(version(nullptr, &installed)) || taken(installed).empty()) {
        writeError("no-webview", "no WebView2 Runtime");
        return 1;
    }
    const fs::path profile = freshFolder();
    if (profile.empty()) {
        writeError("failed", "no temporary folder");
        return 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    wc.hIcon = LoadIconW(instance, L"IDI_ICON1");
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"KmessagingWebLogin";
    RegisterClassExW(&wc);

    int code = 0;
    {
        Window w;
        w.req = req;
        const UINT dpi = GetDpiForSystem();
        // in the middle of the screen without the taskbar
        RECT area{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        const int roomX = area.right - area.left, roomY = area.bottom - area.top;
        const int width = std::min(MulDiv(kWidth, int(dpi), 96), roomX * 95 / 100);
        const int height = std::min(MulDiv(kHeight, int(dpi), 96), roomY * 95 / 100);
        w.hwnd = CreateWindowExW(0, wc.lpszClassName, wide(req.title).c_str(), WS_OVERLAPPEDWINDOW,
                                 area.left + (roomX - width) / 2, area.top + (roomY - height) / 2, width, height,
                                 nullptr, nullptr, instance, nullptr);
        SetWindowLongPtrW(w.hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&w));
        ShowWindow(w.hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(w.hwnd);

        auto *done = new EnvironmentDone(kEnvironmentDone, [&w](HRESULT hr, ICoreWebView2Environment *e) {
            w.onEnvironment(hr, e);
            return S_OK;
        });
        const HRESULT hr = create(nullptr, profile.c_str(), nullptr, done);
        done->Release();
        if (FAILED(hr))
            w.fail("failed", "WebView2: " + hex(hr));

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        code = w.code;
    }
    // the engine's processes hold the folder a moment longer
    for (int i = 0; i < 50; ++i) {
        std::error_code ec;
        fs::remove_all(profile, ec);
        if (!ec && !fs::exists(profile, ec))
            break;
        Sleep(200);
    }
    return code;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    // the pipes as they are: no \r added to the lines
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    const int code = run(instance);
    CoUninitialize();
    return code;
}
