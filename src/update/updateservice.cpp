// kmessaging-update.exe (kmessaging-dev-update.exe): the Windows update
// service. Like browsers' maintenance services it is registered by the
// installer (run as administrator), runs as SYSTEM, starts on demand and
// stops when done. Any signed-in user may start it (the installer lets
// Authenticated Users do only that), and the app does, at quit, with:
//
//   install <installer.exe> <installer.exe.sig> <session id|session id-|->
//
// Nothing of that is trusted: the files are copied into a fresh folder only
// SYSTEM and administrators can write, and the copy must be the installer of
// this flavour, of a newer version than this one, with a good Ed25519
// signature by the built-in key (updatesig.h) before it runs, silently
// (/S /UPDATE). With a session id the app is started again in that session,
// also when nothing could be installed; with a "-" behind it, it is not.
// Meanwhile a small window there says what is going on (progresswindow.h): this
// program again, as the user.
//
//   --install    register (or re-register) the service; the installer calls it
//   --uninstall  stop and remove it; the uninstaller calls it
//   --progress <version> <0|1: the app comes back>  that window
//
// Plain Win32 and OpenSSL, no Qt: small, and little to run as SYSTEM.

#include "progresswindow.h"
#include "updatesig.h"

#include <windows.h>
#include <sddl.h>
#include <userenv.h>
#include <wtsapi32.h>

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

const wchar_t *const kService = L"" KMESSAGING_UPDATE_SERVICE;
const wchar_t *const kDisplay = L"" KMESSAGING_DISPLAY " Update Service";
const char *const kBase = KMESSAGING_PACKAGE_BASE;
const wchar_t *const kExe = L"" KMESSAGING_EXE ".exe";
// the other flavour (stable for dev, dev for stable): an update may move the
// app over to it (Settings > Updates); its installer then removes this one
#ifdef KMESSAGING_IS_DEV
const char *const kOtherBase = "Kmessaging";
const wchar_t *const kOtherExe = L"kmessaging";
#else
const char *const kOtherBase = "Kmessaging-dev";
const wchar_t *const kOtherExe = L"kmessaging-dev";
#endif

SERVICE_STATUS_HANDLE g_status = nullptr;
SERVICE_STATUS g_state{};

fs::path selfPath()
{
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
        if (n == 0)
            return {};
        if (n < buf.size()) {
            buf.resize(n);
            return fs::path(buf);
        }
        buf.resize(buf.size() * 2);
    }
}

// a line in update-service.log beside the program (the last ~64 KB kept)
void log(const std::string &line)
{
    const fs::path file = selfPath().parent_path() / L"update-service.log";
    std::error_code ec;
    if (fs::file_size(file, ec) > 64 * 1024 && !ec)
        fs::rename(file, file.wstring() + L".1", ec);
    std::ofstream out(file, std::ios::app);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%04u-%02u-%02u %02u:%02u:%02u ", t.wYear, t.wMonth, t.wDay, t.wHour,
                  t.wMinute, t.wSecond);
    out << stamp << line << '\n';
}

std::string narrow(const std::wstring &w)
{
    if (w.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

void report(DWORD state, DWORD exitCode = NO_ERROR)
{
    g_state.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_state.dwCurrentState = state;
    g_state.dwWin32ExitCode = exitCode;
    g_state.dwControlsAccepted = 0; // not stopped halfway through an install
    g_state.dwWaitHint = state == SERVICE_START_PENDING ? 5000 : 0;
    if (g_status)
        SetServiceStatus(g_status, &g_state);
}

// a folder no one but SYSTEM and administrators can write in, new (made by
// this call, so no one else made it first), under `parent`
fs::path privateFolder(const fs::path &parent)
{
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, FALSE};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)", SDDL_REVISION_1,
                                                              &sa.lpSecurityDescriptor, nullptr))
        return {};
    fs::path made;
    for (int i = 0; i < 8 && made.empty(); ++i) {
        wchar_t name[48];
        std::swprintf(name, 48, L"update-%08lx%04x", GetTickCount(), unsigned(GetCurrentProcessId() + i) & 0xffff);
        const fs::path dir = parent / name;
        if (CreateDirectoryW(dir.c_str(), &sa))
            made = dir;
    }
    LocalFree(sa.lpSecurityDescriptor);
    return made;
}

std::string readSmall(const fs::path &file)
{
    std::ifstream in(file, std::ios::binary);
    std::string s(4096, '\0');
    in.read(s.data(), std::streamsize(s.size()));
    s.resize(size_t(in.gcount()));
    return s;
}

// a program as the user of that session, on their desktop; its handle, or null
HANDLE startAs(DWORD session, const fs::path &exe, const std::wstring &arguments = {})
{
    HANDLE started = nullptr;
    HANDLE token = nullptr;
    if (!WTSQueryUserToken(session, &token)) {
        log("no user in session " + std::to_string(session) + ": " + std::to_string(GetLastError()));
        return nullptr;
    }
    void *env = nullptr;
    CreateEnvironmentBlock(&env, token, FALSE);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    wchar_t desktop[] = L"winsta0\\default";
    si.lpDesktop = desktop;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exe.wstring() + L"\"" + arguments;
    if (CreateProcessAsUserW(token, exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                             CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, env,
                             exe.parent_path().c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        started = pi.hProcess;
    } else {
        log("could not start " + narrow(exe.filename().wstring()) + ": " + std::to_string(GetLastError()));
    }
    if (env)
        DestroyEnvironmentBlock(env);
    CloseHandle(token);
    return started;
}

// the version of the app that is there: its file's, which can be behind this
// program's (0.10.3's installer passed over an .exe still in use)
std::string appVersion(const fs::path &exe)
{
    DWORD none = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &none);
    std::vector<char> data(size);
    VS_FIXEDFILEINFO *info = nullptr;
    UINT length = 0;
    if (size == 0 || !GetFileVersionInfoW(exe.c_str(), 0, size, data.data())
        || !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void **>(&info), &length) || !info)
        return {};
    return std::to_string(HIWORD(info->dwFileVersionMS)) + '.' + std::to_string(LOWORD(info->dwFileVersionMS)) + '.'
        + std::to_string(HIWORD(info->dwFileVersionLS));
}

// where the other flavour is installed (its installer writes it, as
// administrator)
fs::path otherInstall()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD size = sizeof buf;
    const std::wstring key = std::wstring(L"Software\\") + kOtherExe;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"InstallDir", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr,
                     buf, &size)
        != ERROR_SUCCESS)
        return {};
    return fs::path(buf);
}

// the work; 0 when the update went in. `over`: it is the other flavour's, and
// that is the app from now on
DWORD installUpdate(const std::vector<std::wstring> &args, DWORD session, bool appComesBack, HANDLE *window, bool *over)
{
    const fs::path setup(args[1]), sig(args[2]);
    const std::string name = narrow(setup.filename().wstring());
    // this flavour's installer, or the other one's (the app going over to
    // it), newer than this one
    const std::regex re(std::string("^") + kBase + R"(-(\d+(?:\.\d+){1,3})-windows-x64-setup\.exe$)");
    std::smatch m;
    bool toOther = false;
    if (!std::regex_match(name, m, re)) {
        const std::regex other(std::string("^") + kOtherBase + R"(-(\d+(?:\.\d+){1,3})-windows-x64-setup\.exe$)");
        toOther = std::regex_match(name, m, other);
    }
    if (m.empty() || sig.filename().wstring() != setup.filename().wstring() + L".sig") {
        log("refused: " + name + " is not this app's installer");
        return ERROR_INVALID_PARAMETER;
    }
    std::string have = appVersion(selfPath().parent_path() / kExe);
    if (have.empty() || kmupdate::newerVersion(have, KMESSAGING_VERSION))
        have = KMESSAGING_VERSION;
    if (!kmupdate::newerVersion(m[1].str(), have)) {
        log("refused: " + m[1].str() + " is not newer than " + have);
        return ERROR_INVALID_PARAMETER;
    }

    const fs::path home = selfPath().parent_path();
    const fs::path work = privateFolder(home);
    if (work.empty()) {
        log("no private folder: " + std::to_string(GetLastError()));
        return ERROR_ACCESS_DENIED;
    }
    const fs::path setupCopy = work / setup.filename();
    DWORD result = ERROR_INVALID_DATA;
    std::error_code ec;
    if (!CopyFileW(setup.c_str(), setupCopy.c_str(), TRUE)) {
        log("could not copy " + name + ": " + std::to_string(GetLastError()));
        result = GetLastError();
    } else {
        // the copy is what is checked and run: the user's file may change
        const std::string sha = kmupdate::sha256File(setupCopy);
        const std::string signature = readSmall(sig);
        if (sha.empty() || !kmupdate::verify(name, sha, signature)) {
            log("refused: " + name + " has no valid signature");
        } else {
            log("installing " + name + " (" + sha + ")");
            if (session != DWORD(-1))
                *window = startAs(session, selfPath(),
                                  L" --progress " + std::wstring(m[1].first, m[1].second) + (appComesBack ? L" 1" : L" 0"));
            STARTUPINFOW si{};
            si.cb = sizeof si;
            PROCESS_INFORMATION pi{};
            // (/FROMOTHER: the other flavour's installer removes this install after)
            std::wstring cmd = L"\"" + setupCopy.wstring() + L"\" /S /UPDATE" + (toOther ? L" /FROMOTHER" : L"");
            if (!CreateProcessW(setupCopy.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                work.c_str(), &si, &pi)) {
                result = GetLastError();
                log("could not run the installer: " + std::to_string(result));
            } else {
                CloseHandle(pi.hThread);
                WaitForSingleObject(pi.hProcess, 15 * 60 * 1000);
                DWORD code = 1;
                GetExitCodeProcess(pi.hProcess, &code);
                CloseHandle(pi.hProcess);
                log("installer finished: " + std::to_string(code));
                result = code == 0 ? NO_ERROR : ERROR_INSTALL_FAILURE;
                *over = toOther && code == 0;
            }
        }
    }
    fs::remove_all(work, ec);
    // (the user's download is left to the app to remove: deleting a path a
    // user names, as SYSTEM, could be turned on another file by links)
    return result;
}

// an update asked for, from the app's quitting to its being back
DWORD handle(const std::vector<std::wstring> &args)
{
    if (args.size() != 4 || args[0] != L"install") {
        log("bad request");
        return ERROR_INVALID_PARAMETER;
    }
    DWORD session = DWORD(-1);
    wchar_t *end = nullptr;
    const unsigned long n = std::wcstoul(args[3].c_str(), &end, 10);
    const std::wstring rest(end);
    if (end != args[3].c_str() && (rest.empty() || rest == L"-"))
        session = DWORD(n);
    const bool appComesBack = session != DWORD(-1) && rest.empty();

    HANDLE window = nullptr;
    bool over = false;
    const DWORD result = installUpdate(args, session, appComesBack, &window, &over);
    // whatever came of it, the app the user had is there again
    if (appComesBack) {
        fs::path app = selfPath().parent_path() / kExe;
        if (const fs::path other = over ? otherInstall() : fs::path(); !other.empty())
            app = other / (std::wstring(kOtherExe) + L".exe");
        if (HANDLE started = startAs(session, app)) {
            CloseHandle(started);
            if (window)
                Sleep(2500); // until its window is up
        }
    }
    if (window) {
        TerminateProcess(window, 0);
        CloseHandle(window);
    }
    return result;
}

void WINAPI serviceMain(DWORD argc, LPWSTR *argv)
{
    g_status = RegisterServiceCtrlHandlerExW(
        kService, [](DWORD, DWORD, LPVOID, LPVOID) -> DWORD { return NO_ERROR; }, nullptr);
    if (!g_status)
        return;
    report(SERVICE_RUNNING);
    // what an update left: old copies (renamed by the installer, as a running
    // program can't be overwritten)
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(selfPath().parent_path(), ec))
        if (entry.path().extension() == L".old") {
            std::error_code busy;
            fs::remove(entry.path(), busy);
        }
    std::vector<std::wstring> args;
    for (DWORD i = 1; i < argc; ++i)
        args.emplace_back(argv[i]);
    DWORD result = NO_ERROR;
    if (!args.empty())
        result = handle(args);
    report(SERVICE_STOPPED, result == NO_ERROR ? NO_ERROR : ERROR_SERVICE_SPECIFIC_ERROR);
}

int registerService()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) {
        std::fprintf(stderr, "OpenSCManager: %lu\n", GetLastError());
        return 1;
    }
    const std::wstring bin = L"\"" + selfPath().wstring() + L"\"";
    SC_HANDLE svc = CreateServiceW(scm, kService, kDisplay, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                   SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, bin.c_str(), nullptr, nullptr, nullptr,
                                   nullptr, nullptr);
    if (!svc && GetLastError() == ERROR_SERVICE_EXISTS) {
        svc = OpenServiceW(scm, kService, SERVICE_ALL_ACCESS);
        if (svc)
            ChangeServiceConfigW(svc, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                                 bin.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, kDisplay);
    }
    if (!svc) {
        std::fprintf(stderr, "CreateService: %lu\n", GetLastError());
        CloseServiceHandle(scm);
        return 1;
    }
    SERVICE_DESCRIPTIONW desc{const_cast<wchar_t *>(L"Installs signed updates of " KMESSAGING_DISPLAY
                                                    " without asking for administrator rights.")};
    ChangeServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, &desc);
    // SYSTEM and administrators as usual; any signed-in user may start it
    // and read its state and configuration (the app finds it that way)
    PSECURITY_DESCRIPTOR sd = nullptr;
    int rc = 0;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;CCLCSWRPWPDTLOCRRC;;;SY)(A;;CCDCLCSWRPWPDTLOCRSDRCWDWO;;;BA)(A;;CCLCRPRC;;;AU)", SDDL_REVISION_1,
            &sd, nullptr)) {
        if (!SetServiceObjectSecurity(svc, DACL_SECURITY_INFORMATION, sd)) {
            std::fprintf(stderr, "SetServiceObjectSecurity: %lu\n", GetLastError());
            rc = 1;
        }
        LocalFree(sd);
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return rc;
}

int unregisterService()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    SC_HANDLE svc = scm ? OpenServiceW(scm, kService, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE) : nullptr;
    if (!svc) {
        if (scm)
            CloseServiceHandle(scm);
        return 0; // not there: nothing to do
    }
    SERVICE_STATUS st{};
    ControlService(svc, SERVICE_CONTROL_STOP, &st);
    const int rc = DeleteService(svc) ? 0 : 1;
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return rc;
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (argc == 2 && std::wcscmp(argv[1], L"--install") == 0)
        return registerService();
    if (argc == 2 && std::wcscmp(argv[1], L"--uninstall") == 0)
        return unregisterService();
    if (argc == 4 && std::wcscmp(argv[1], L"--progress") == 0)
        return kmupdate::showProgress(argv[2], std::wcscmp(argv[3], L"1") == 0);
    SERVICE_TABLE_ENTRYW table[] = {{const_cast<wchar_t *>(kService), serviceMain}, {nullptr, nullptr}};
    if (!StartServiceCtrlDispatcherW(table)) {
        std::fprintf(stderr, "%s update service: started by Windows, or with --install / --uninstall\n",
                     KMESSAGING_DISPLAY);
        return 1;
    }
    return 0;
}
