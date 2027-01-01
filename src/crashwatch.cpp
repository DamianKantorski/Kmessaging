#include "crashwatch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <cstring>
#include <string>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "crashlog.h"
#elif !defined(Q_OS_ANDROID)
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <execinfo.h>
#include <fcntl.h>
#include <iterator>
#include <link.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif
#endif

using namespace Qt::StringLiterals;

namespace
{
constexpr char kWindow[] = "--crashed";
bool s_window = false;
bool s_unseen = false;

// what is there already is from the last time
void putAside()
{
    const QString now = crashwatch::file();
    if (QFileInfo(now).size() > 0) {
        QFile::remove(crashwatch::seenFile());
        QFile::rename(now, crashwatch::seenFile());
        s_unseen = true;
    }
}
}

QString crashwatch::file()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/kmessaging/" KMESSAGING_EXE ".crash"_s;
}

QString crashwatch::seenFile()
{
    return file() + u".last"_s;
}

bool crashwatch::isWindow()
{
    return s_window;
}

bool crashwatch::takeUnseen()
{
    return std::exchange(s_unseen, false);
}

void crashwatch::setSeen()
{
    putAside();
    s_unseen = false;
}

#ifdef Q_OS_WIN

namespace
{
constexpr wchar_t kWait[] = L"--wait-for-crash";
HANDLE s_waiting = nullptr;

HANDLE run(std::wstring arguments)
{
    wchar_t self[32768];
    if (!GetModuleFileNameW(nullptr, self, 32768))
        return nullptr;
    std::wstring line = L"\"" + std::wstring(self) + L"\" " + arguments;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(self, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
}

bool crashwatch::start(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], kWindow) == 0) {
        s_window = true;
        return true;
    }
    if (argc > 2 && std::strcmp(argv[1], "--wait-for-crash") == 0) {
        if (HANDLE app = OpenProcess(SYNCHRONIZE, FALSE, DWORD(std::strtoul(argv[2], nullptr, 10)))) {
            SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
            WaitForSingleObject(app, INFINITE);
            CloseHandle(app);
            if (QFileInfo(file()).size() > 0) {
                if (HANDLE window = run(L"--crashed"))
                    CloseHandle(window);
            }
        }
        return false;
    }
    return true;
}

void crashwatch::watch()
{
    QDir().mkpath(QFileInfo(file()).absolutePath());
    putAside();
    alsoCrashLog(file());
    s_waiting = run(std::wstring(kWait) + L" " + std::to_wstring(GetCurrentProcessId()));
}

void crashwatch::withGo(const void *)
{
}

void crashwatch::finished()
{
    if (s_waiting) {
        TerminateProcess(s_waiting, 0);
        CloseHandle(std::exchange(s_waiting, nullptr));
    }
}

#elif defined(Q_OS_ANDROID)

// The system shows that an app died, and keeps where; here only what the
// bridge (Go) says when it does, told at the next start.
bool crashwatch::start(int, char **)
{
    return true;
}

void crashwatch::watch()
{
    QDir().mkpath(QFileInfo(file()).absolutePath());
    putAside();
}

void crashwatch::withGo(const void *)
{
}

void crashwatch::finished()
{
}

#else

namespace
{
pid_t s_waiting = -1;
int s_alive = -1; // the pipe's end that closes when this process ends
int s_fd = -1;    // the file, open before anything is wrong
volatile sig_atomic_t s_dying = 0;
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
alignas(16) char s_stack[64 * 1024]; // a stack that ran out can't take the handler

void say(const char *text)
{
    if (write(s_fd, text, strlen(text)) < 0) {
    }
}

void sayNumber(unsigned long long n, unsigned base)
{
    char text[32];
    char *p = text + sizeof text - 1;
    *p = 0;
    do
        *--p = "0123456789abcdef"[n % base];
    while (n /= base);
    say(p);
}

// (only what may be called in a signal handler)
void onSignal(int sig, siginfo_t *info, void *)
{
    if (!s_dying) {
        s_dying = 1;
        // Go says itself what it dies of, then aborts: not said twice
        struct stat st;
        if (fstat(s_fd, &st) != 0 || st.st_size == 0) {
            say(sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGILL ? "SIGILL"
                : sig == SIGFPE ? "SIGFPE" : "SIGABRT");
            if (sig != SIGABRT) {
                say(" at 0x");
                sayNumber(reinterpret_cast<uintptr_t>(info->si_addr), 16);
            }
            say(" in thread ");
            sayNumber(gettid(), 10);
            char name[17] = "";
            prctl(PR_GET_NAME, name);
            say(" (");
            say(name);
            say("), Kmessaging " KMESSAGING_VERSION "\n");
            // module(function+offset), without allocating
            void *frames[64];
            backtrace_symbols_fd(frames, backtrace(frames, 64), s_fd);
        }
    }
    // on with what the system does: the core dump
    signal(sig, SIG_DFL);
    raise(sig);
}

// Go's library: where it is, and the handlers it put in
uintptr_t s_goFrom = 0, s_goTo = 0;
struct sigaction s_go[std::size(kSignals)];

// what Go asks of one who comes before its handler: hand over what happens
// in its code (os/signal, "Non-Go programs that call Go code"). It gives back
// to onSignal what it can't deal with
void beforeGo(int sig, siginfo_t *info, void *context)
{
#if defined(__x86_64__)
    const uintptr_t pc = uintptr_t(static_cast<ucontext_t *>(context)->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
    const uintptr_t pc = uintptr_t(static_cast<ucontext_t *>(context)->uc_mcontext.pc);
#else
    const uintptr_t pc = s_goFrom;
#endif
    if (pc >= s_goFrom && pc < s_goTo) {
        for (size_t i = 0; i < std::size(kSignals); ++i) {
            if (kSignals[i] == sig && (s_go[i].sa_flags & SA_SIGINFO) && s_go[i].sa_sigaction) {
                s_go[i].sa_sigaction(sig, info, context);
                return;
            }
        }
    }
    onSignal(sig, info, context);
}

[[noreturn]] void wait(int fd, const char *self, const char *file)
{
    prctl(PR_SET_NAME, "km-crashwatch");
    // (Ctrl+C in the terminal is for the app; its end is ours too)
    signal(SIGINT, SIG_IGN);
    char c;
    while (read(fd, &c, 1) < 0 && errno == EINTR) {
    }
    struct stat st;
    if (stat(file, &st) == 0 && st.st_size > 0) {
        signal(SIGINT, SIG_DFL);
        execl(self, self, kWindow, nullptr);
    }
    _exit(0);
}
}

bool crashwatch::start(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], kWindow) == 0) {
        s_window = true;
        return true;
    }
    // the program by its path, not /proc/self/exe: after an update that is
    // the old one, with the new version's libraries
    char self[PATH_MAX] = "";
    if (readlink("/proc/self/exe", self, sizeof self - 1) <= 0)
        return true;
    const QByteArray path = QFile::encodeName(file());
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0)
        return true;
    s_waiting = fork();
    if (s_waiting == 0) {
        close(ends[1]);
        wait(ends[0], self, path.constData());
    }
    close(ends[0]);
    s_alive = ends[1];
    return true;
}

void crashwatch::watch()
{
    QDir().mkpath(QFileInfo(file()).absolutePath());
    putAside();
    s_fd = open(QFile::encodeName(file()).constData(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (s_fd < 0)
        return;
    // (its first call loads a library: not in the handler)
    void *frame[1];
    backtrace(frame, 1);
    const stack_t stack{.ss_sp = s_stack, .ss_flags = 0, .ss_size = sizeof s_stack};
    sigaltstack(&stack, nullptr);
    // before the bridge's library is loaded: Go keeps the handlers it finds
    // for what is not its own
    struct sigaction sa{};
    sa.sa_sigaction = onSignal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    for (int s : kSignals)
        sigaction(s, &sa, nullptr);
}

void crashwatch::withGo(const void *inside)
{
    if (s_fd < 0)
        return;
    s_goFrom = uintptr_t(inside);
    dl_iterate_phdr([](dl_phdr_info *lib, size_t, void *) {
        uintptr_t from = UINTPTR_MAX, to = 0;
        for (int i = 0; i < lib->dlpi_phnum; ++i) {
            const auto &part = lib->dlpi_phdr[i];
            if (part.p_type == PT_LOAD && (part.p_flags & PF_X)) {
                from = qMin(from, uintptr_t(lib->dlpi_addr + part.p_vaddr));
                to = qMax(to, uintptr_t(lib->dlpi_addr + part.p_vaddr + part.p_memsz));
            }
        }
        if (s_goFrom < from || s_goFrom >= to)
            return 0;
        s_goFrom = from;
        s_goTo = to;
        return 1;
    }, nullptr);
    if (!s_goTo)
        return;
    struct sigaction sa{};
    sa.sa_sigaction = beforeGo;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    for (size_t i = 0; i < std::size(kSignals); ++i) {
        struct sigaction now;
        // (SIGABRT it leaves to us)
        if (sigaction(kSignals[i], nullptr, &now) == 0 && now.sa_sigaction != onSignal && now.sa_sigaction != beforeGo) {
            s_go[i] = now;
            sigaction(kSignals[i], &sa, nullptr);
        }
    }
}

void crashwatch::finished()
{
    s_dying = 1;
    if (s_waiting > 0) {
        kill(s_waiting, SIGTERM);
        waitpid(s_waiting, nullptr, 0);
        s_waiting = -1;
    }
}
#endif
