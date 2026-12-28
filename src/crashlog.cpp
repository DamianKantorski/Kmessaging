#include "crashlog.h"

#include <QString>

#include <windows.h>

#include <cstdarg>
#include <csignal>
#include <cstring>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <typeinfo>

namespace {

// the log, and the file of this crash alone
wchar_t s_path[2][MAX_PATH * 2] = {};
HANDLE s_file[2] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
volatile LONG s_once = 0;

// plain Win32 writes: nothing that allocates or takes Qt's locks
void put(const char *s)
{
    for (int i = 0; i < 2; ++i) {
        if (s_file[i] == INVALID_HANDLE_VALUE && s_path[i][0])
            s_file[i] = CreateFileW(s_path[i], FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD n = 0;
        if (s_file[i] != INVALID_HANDLE_VALUE)
            WriteFile(s_file[i], s, DWORD(strlen(s)), &n, nullptr);
    }
}

void putf(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    put(buf);
}

// "libfoo.dll+0x1234" for an address
void frame(int i, DWORD64 pc)
{
    HMODULE mod = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(pc), &mod) && mod) {
        char full[MAX_PATH];
        if (GetModuleFileNameA(mod, full, MAX_PATH)) {
            const char *b = strrchr(full, '\\');
            snprintf(name, sizeof name, "%s", b ? b + 1 : full);
        }
        putf("  #%02d %s+0x%llx\r\n", i, name, (unsigned long long)(pc - DWORD64(mod)));
    } else {
        putf("  #%02d 0x%llx\r\n", i, (unsigned long long)pc);
    }
}

// x64 unwinding through the modules' .pdata (GCC writes it too)
void walk(CONTEXT ctx)
{
    put("stack:\r\n");
    for (int i = 0; i < 64 && ctx.Rip; ++i) {
        frame(i, ctx.Rip);
        DWORD64 base = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &base, nullptr);
        if (!fn) {
            // a leaf function: the return address is on top of the stack
            ctx.Rip = *reinterpret_cast<DWORD64 *>(ctx.Rsp);
            ctx.Rsp += 8;
            continue;
        }
        PVOID data = nullptr;
        DWORD64 frameBase = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, ctx.Rip, fn, &ctx, &data, &frameBase, nullptr);
    }
}

void header(const char *what)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    putf("%02d:%02d:%02d.%03d CRASH (%s) in thread %lu\r\n", t.wHour, t.wMinute, t.wSecond,
         t.wMilliseconds, what, GetCurrentThreadId());
}

bool first()
{
    return InterlockedExchange(&s_once, 1) == 0;
}

void walkHere()
{
    CONTEXT ctx;
    RtlCaptureContext(&ctx);
    walk(ctx);
}

LONG WINAPI onFault(EXCEPTION_POINTERS *e)
{
    if (first()) {
        header("exception");
        const EXCEPTION_RECORD *r = e->ExceptionRecord;
        putf("code 0x%08lx at ", r->ExceptionCode);
        frame(0, DWORD64(r->ExceptionAddress));
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
            putf("  %s address 0x%llx\r\n", r->ExceptionInformation[0] == 0 ? "reading" :
                                            r->ExceptionInformation[0] == 1 ? "writing" : "executing",
                 (unsigned long long)r->ExceptionInformation[1]);
        walk(*e->ContextRecord);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void onTerminate()
{
    if (first()) {
        header("std::terminate");
        if (std::exception_ptr p = std::current_exception()) {
            try {
                std::rethrow_exception(p);
            } catch (const std::exception &x) {
                putf("uncaught %s: %s\r\n", typeid(x).name(), x.what());
            } catch (...) {
                put("uncaught exception of an unknown type\r\n");
            }
        } else {
            put("no exception (terminate called directly)\r\n");
        }
        walkHere();
    }
    // no abort(): the UCRT's fast fail would skip nothing more to say
    TerminateProcess(GetCurrentProcess(), 3);
}

void onAbort(int)
{
    if (first()) {
        header("abort");
        walkHere();
    }
    TerminateProcess(GetCurrentProcess(), 3);
}

void onBadParameter(const wchar_t *expr, const wchar_t *fn, const wchar_t *file, unsigned line, uintptr_t)
{
    if (first()) {
        header("invalid C runtime parameter");
        char buf[512];
        snprintf(buf, sizeof buf, "%ls in %ls (%ls:%u)\r\n", expr ? expr : L"?", fn ? fn : L"?",
                 file ? file : L"?", line);
        put(buf);
        walkHere();
    }
    TerminateProcess(GetCurrentProcess(), 3);
}

} // namespace

void installCrashLog(const QString &logPath)
{
    const std::wstring p = logPath.toStdWString();
    wcsncpy(s_path[0], p.c_str(), MAX_PATH * 2 - 1);
    SetUnhandledExceptionFilter(onFault);
    std::set_terminate(onTerminate);
    signal(SIGABRT, onAbort);
    _set_invalid_parameter_handler(onBadParameter);
    // abort() without the "report to Microsoft" fast fail, so SIGABRT runs
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}

void alsoCrashLog(const QString &path)
{
    const std::wstring p = path.toStdWString();
    wcsncpy(s_path[1], p.c_str(), MAX_PATH * 2 - 1);
}
