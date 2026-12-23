#pragma once

// kmessaging-weblogin: a window with a network's own login page, for the
// cookies step of a bridge login (Messenger, Instagram). The app starts it,
// writes what to open to its standard input and reads the session's cookies
// from its standard output: through the pipe only, never in arguments (other
// programs see those) or in a file. The window has a profile of its own that
// ends with it; no other browser's data is read.
//
// Lines of tab-separated fields, UTF-8. In:
//   url <address>             title <window title>        agent <user agent>
//   pattern <regex>           the address once logged in; none: any
//   cookie <name> <domain> <0|1 required>
//   set <name> <value> <domain> <path>    put into the profile first
//   script <start|ready> <hex>            the bridge's JavaScript, for every
//                             page: before the page's own scripts, or once it
//                             is there (declines optional cookies, goes on
//                             from Facebook to Messenger). Its result is not
//                             waited for: the cookies say when it is done
//   end
// Out:
//   cookie <name> <value>     each one found, then: done
//   cancel                    the window was closed
//   error <code> <message>    code: no-webview (Windows without the WebView2
//                             Runtime), failed
//
// Two programs with this one protocol: weblogin_qt.cpp (Linux, QtWebEngine)
// and weblogin_win.cpp (Windows, WebView2: Qt has no WebEngine for MinGW, and
// WebView2 is part of Windows). Plain C++ here, for both.

#include <algorithm>
#include <cctype>
#include <iostream>
#include <map>
#include <regex>
#include <string>
#include <vector>

namespace weblogin {

struct Wanted
{
    std::string name;
    std::string domain; // without a leading dot
    bool required = false;
};

struct Initial
{
    std::string name, value, domain, path;
};

struct Request
{
    std::string url, title, agent, pattern;
    std::vector<Wanted> cookies;
    std::vector<Initial> initial;
    std::string startScript, readyScript;

    bool valid() const { return url.rfind("https://", 0) == 0 && !cookies.empty(); }
};

inline std::vector<std::string> split(const std::string &line)
{
    std::vector<std::string> out(1);
    for (char c : line) {
        if (c == '\t')
            out.emplace_back();
        else if (c != '\r' && c != '\n')
            out.back() += c;
    }
    return out;
}

inline std::string fromHex(const std::string &hex)
{
    std::string out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        out += char(std::stoi(hex.substr(i, 2), nullptr, 16));
    return out;
}

inline Request readRequest(std::istream &in)
{
    Request r;
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> f = split(line);
        const std::string kind = f[0];
        f.resize(5);
        if (kind == "end")
            break;
        if (kind == "url")
            r.url = f[1];
        else if (kind == "title")
            r.title = f[1];
        else if (kind == "agent")
            r.agent = f[1];
        else if (kind == "pattern")
            r.pattern = f[1];
        else if (kind == "cookie")
            r.cookies.push_back({f[1], f[2].rfind('.', 0) == 0 ? f[2].substr(1) : f[2], f[3] == "1"});
        else if (kind == "set")
            r.initial.push_back({f[1], f[2], f[3], f[4].empty() ? "/" : f[4]});
        else if (kind == "script")
            (f[1] == "start" ? r.startScript : r.readyScript) = fromHex(f[2]);
    }
    return r;
}

// the host of an https address, lower case; empty for anything else
inline std::string hostOf(const std::string &url)
{
    if (url.rfind("https://", 0) != 0)
        return {};
    std::string h = url.substr(8, url.find_first_of("/?#", 8) - 8);
    if (const auto at = h.rfind('@'); at != std::string::npos)
        h.erase(0, at + 1);
    h.erase(std::min(h.find(':'), h.size()));
    for (char &c : h)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return h;
}

// domain itself or below it
inline bool within(std::string host, const std::string &domain)
{
    if (host.rfind('.', 0) == 0)
        host.erase(0, 1);
    return host == domain
        || (host.size() > domain.size() && host.compare(host.size() - domain.size() - 1, std::string::npos, "." + domain) == 0);
}

inline bool urlMatches(const Request &r, const std::string &url)
{
    if (r.pattern.empty())
        return !hostOf(url).empty();
    try {
        return std::regex_search(url, std::regex(r.pattern, std::regex::ECMAScript));
    } catch (const std::regex_error &) {
        return false;
    }
}

// The window, in pixels at 100% scaling, no larger than the screen allows.
// Facebook shows its QR code (logging in with the phone) only on a page about
// 1100 wide: a narrower window gets the page smaller, not narrower.
constexpr int kWidth = 1280, kHeight = 900, kPageWidth = 1200;

inline double zoomFor(double width)
{
    return width >= kPageWidth ? 1.0 : std::max(0.5, width / kPageWidth);
}

using Found = std::map<std::string, std::string>;

inline bool complete(const Request &r, const Found &found)
{
    for (const Wanted &w : r.cookies) {
        const auto it = found.find(w.name);
        if (w.required && (it == found.end() || it->second.empty()))
            return false;
    }
    return true;
}

inline void writeDone(const Request &r, const Found &found)
{
    for (const Wanted &w : r.cookies) {
        const auto it = found.find(w.name);
        if (it != found.end() && !it->second.empty())
            std::cout << "cookie\t" << w.name << '\t' << it->second << '\n';
    }
    std::cout << "done" << std::endl;
}

inline void writeCancel()
{
    std::cout << "cancel" << std::endl;
}

inline void writeError(const std::string &code, std::string message)
{
    for (char &c : message) {
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    }
    std::cout << "error\t" << code << '\t' << message << std::endl;
}

} // namespace weblogin
