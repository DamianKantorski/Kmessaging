// Installs a downloaded update of the .deb or Arch package:
//
//   package-update <file>      (as root, by pkexec; <file>.sig beside it)
//
// The app runs it once the user has typed the password. The file lies in the
// user's own folder, where it could be exchanged at any moment: so it is
// copied where only root writes, and it is the copy that is checked - a
// newer version of this very package, signed with the key built in - and
// handed to apt or pacman. Nothing the app says is trusted, only the
// signature. Plain C++ and OpenSSL, as the Windows update service.

#include "updatesig.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <regex>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

enum Exit { Done = 0, BadCall = 2, NotGenuine = 3, NotNewer = 4, NotInstalled = 5 };

constexpr off_t kMaxSize = off_t(1) << 30;

int fail(Exit code, const std::string &why)
{
    std::fprintf(stderr, "%s\n", why.c_str());
    return code;
}

struct Fd
{
    int fd = -1;
    ~Fd()
    {
        if (fd >= 0)
            close(fd);
    }
};

// a plain file of the user who asked, not a link, a device or someone else's
bool openOwn(const std::string &path, off_t max, Fd &out, off_t &size)
{
    out.fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st{};
    if (out.fd < 0 || fstat(out.fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > max)
        return false;
    const char *uid = std::getenv("PKEXEC_UID");
    if (uid && std::to_string(st.st_uid) != uid)
        return false;
    size = st.st_size;
    return true;
}

bool copyTo(int from, const std::string &path, off_t size)
{
    Fd to;
    to.fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (to.fd < 0)
        return false;
    std::vector<char> buf(1 << 20);
    off_t left = size;
    while (left > 0) {
        const ssize_t n = read(from, buf.data(), size_t(std::min<off_t>(left, off_t(buf.size()))));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        for (ssize_t at = 0; at < n;) {
            const ssize_t w = write(to.fd, buf.data() + at, size_t(n - at));
            if (w < 0 && errno == EINTR)
                continue;
            if (w <= 0)
                return false;
            at += w;
        }
        left -= n;
    }
    return fsync(to.fd) == 0;
}

int run(const std::vector<std::string> &command)
{
    std::vector<char *> argv;
    for (const std::string &s : command)
        argv.push_back(const_cast<char *>(s.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        const int null = open("/dev/null", O_RDONLY);
        if (null >= 0)
            dup2(null, STDIN_FILENO);
        execv(argv[0], argv.data());
        _exit(127);
    }
    int status = 0;
    while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR) { }
    return pid > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

// removed whatever way we leave
struct TempDir
{
    std::string path;
    ~TempDir()
    {
        std::error_code ec;
        if (!path.empty())
            fs::remove_all(path, ec);
    }
};

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2 || argv[1][0] != '/')
        return fail(BadCall, "usage: package-update <absolute path of the package>");
    const std::string source = argv[1];
    if (geteuid() != 0)
        return fail(BadCall, "has to run as root (pkexec)");

    // the environment is the caller's: none of it for what runs as root
    const std::string uid = std::getenv("PKEXEC_UID") ? std::getenv("PKEXEC_UID") : "";
    clearenv();
    setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("LC_ALL", "C.UTF-8", 1);
    setenv("HOME", "/root", 1);
    setenv("DEBIAN_FRONTEND", "noninteractive", 1);
    if (!uid.empty())
        setenv("PKEXEC_UID", uid.c_str(), 1);
    umask(022);
    if (chdir("/") != 0)
        return fail(BadCall, "no root folder");

    // this package's own files, and only for a system that has its tool
    const std::string name = fs::path(source).filename().string();
    static const std::regex deb("^" KMESSAGING_EXE "_([0-9]+(\\.[0-9]+){1,3})_amd64\\.deb$");
    static const std::regex arch("^" KMESSAGING_EXE "-([0-9]+(\\.[0-9]+){1,3})-[0-9]+-x86_64\\.pkg\\.tar\\.zst$");
    std::smatch m;
    std::vector<std::string> command;
    if (std::regex_match(name, m, deb) && access("/usr/bin/apt-get", X_OK) == 0)
        command = {"/usr/bin/apt-get", "-y", "-q", "--no-remove", "-o", "DPkg::Lock::Timeout=120",
                   "-o", "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold", "install"};
    else if (std::regex_match(name, m, arch) && access("/usr/bin/pacman", X_OK) == 0)
        command = {"/usr/bin/pacman", "-U", "--noconfirm", "--noprogressbar"};
    else
        return fail(BadCall, "not a package of this program for this system: " + name);
    if (!kmupdate::newerVersion(m[1].str(), KMESSAGING_VERSION))
        return fail(NotNewer, "not newer than " KMESSAGING_VERSION ": " + name);

    Fd file, sigFile;
    off_t size = 0, sigSize = 0;
    if (!openOwn(source, kMaxSize, file, size) || !openOwn(source + ".sig", 4096, sigFile, sigSize))
        return fail(BadCall, "can't read the package or its signature");
    std::string sig(size_t(sigSize), '\0');
    if (read(sigFile.fd, sig.data(), sig.size()) != ssize_t(sig.size()))
        return fail(BadCall, "can't read the signature");

    char dir[] = "/var/cache/" KMESSAGING_EXE "-update-XXXXXX";
    if (!mkdtemp(dir))
        return fail(NotInstalled, std::string("no room for the package: ") + std::strerror(errno));
    TempDir temp{dir};
    // (apt reads it as a user of its own)
    chmod(dir, 0755);
    const std::string copy = temp.path + "/" + name;
    if (!copyTo(file.fd, copy, size))
        return fail(NotInstalled, std::string("could not copy the package: ") + std::strerror(errno));
    if (!kmupdate::verify(name, kmupdate::sha256File(copy), sig))
        return fail(NotGenuine, "the package has no valid signature");

    command.push_back(copy);
    if (const int code = run(command); code != 0)
        return fail(NotInstalled, "the package manager ended with an error (" + std::to_string(code) + ")");
    return Done;
}
