#include "redact.h"

#include <QCryptographicHash>
#include <QDir>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <functional>

using namespace Qt::StringLiterals;

namespace
{
QString replaced(const QString &in, const QRegularExpression &re, const std::function<QString(const QRegularExpressionMatch &)> &with)
{
    QString out;
    qsizetype at = 0;
    for (auto it = re.globalMatch(in); it.hasNext();) {
        const auto m = it.next();
        out += QStringView(in).mid(at, m.capturedStart() - at);
        out += with(m);
        at = m.capturedEnd();
    }
    return at == 0 ? in : out + QStringView(in).mid(at);
}
}

Redactor::Redactor()
{
    m_secret.resize(32);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(m_secret.data()),
                                         reinterpret_cast<quint32 *>(m_secret.data()) + 8);
}

QString Redactor::named(QLatin1StringView kind, const QString &what) const
{
    const QByteArray h = QCryptographicHash::hash(m_secret + what.toUtf8(), QCryptographicHash::Sha256);
    return u'<' + kind + u'-' + QString::fromLatin1(h.toHex().left(6)) + u'>';
}

QString Redactor::line(const QString &text) const
{
    QString s = text;
    // the user's folder, and with it their name
    for (const QString &home : {QDir::homePath(), QDir::toNativeSeparators(QDir::homePath())}) {
        if (home.size() > 3)
            s.replace(home, u"~"_s, Qt::CaseInsensitive);
    }
    // (the name alone too: in the bridge's pipe on Windows)
    if (const QString user = QDir(QDir::homePath()).dirName(); user.size() > 2 && user != "root"_L1) {
        const QRegularExpression re(u"(?<![A-Za-z0-9])"_s + QRegularExpression::escape(user) + u"(?![A-Za-z0-9])"_s,
                                    QRegularExpression::CaseInsensitiveOption);
        s.replace(re, u"<user>"_s);
    }
    // what logs somebody in: a header with all it holds (a cookie header is
    // many pairs), and any field whose name ends in one of these
    static const QRegularExpression header(
        u"(\\b(?:set-)?cookie\\s*:\\s*|\\b(?:proxy-)?authorization\"?\\s*[=:]\\s*\"?)(?![\\s\"{])[^\"'\\r\\n]+"_s,
        QRegularExpression::CaseInsensitiveOption);
    s = replaced(s, header, [](const auto &m) { return m.captured(1) + u"<hidden>"_s; });
    static const QRegularExpression bearer(u"\\b(Bearer\\s+)[^\\s\"',;]+"_s, QRegularExpression::CaseInsensitiveOption);
    s = replaced(s, bearer, [](const auto &m) { return m.captured(1) + u"<hidden>"_s; });
    static const QRegularExpression login(
        u"((?<![\\w-])[\\w-]*(?:cookies?|passwords?|passwd|passphrase|token|secret|[_-]key|apikey|api_hash|sessionid|session_id"
        "|csrf|jwt|credentials?|mnemonic|seed|otp|pin|xs|c_user|datr)[\"']?\\s*[=:]\\s*)"
        "(\"(?:[^\"\\\\]|\\\\.)*\"|'[^']*'|\\{[^}]*\\}|\\[[^\\]]*\\]|[^\\s,;}\\]]+)"_s,
        QRegularExpression::CaseInsensitiveOption);
    s = replaced(s, login, [](const auto &m) { return m.captured(1) + u"<hidden>"_s; });
    // values of fields that hold what people are called, write or look for
    // (the daemon's key=value and key="...", JSON's "key":"...")
    static const QRegularExpression field(
        u"(\\b(?:display_?name|full_?name|first_?name|last_?name|push_?name|contact(?:_name)?|nickname|username|profile_name"
        "|name|body|caption|text|title|topic|query|message_text|email|phone|cookies?|password|token|secret|key)\"?\\s*[=:]\\s*)"
        "(\"(?:[^\"\\\\]|\\\\.)*\"|\\{[^}]*\\}|[^\\s,;}\\]]+)"_s,
        QRegularExpression::CaseInsensitiveOption);
    s = replaced(s, field, [](const auto &m) { return m.captured(1) + u"<hidden>"_s; });
    // of an address only the site
    static const QRegularExpression url(u"\\b((?:https?|wss?)://)(?:[^\\s/@\"]*@)?([^\\s/\"'<>?#]+)[^\\s\"'<>]*"_s,
                                        QRegularExpression::CaseInsensitiveOption);
    s = replaced(s, url, [](const auto &m) { return m.captured(1) + m.captured(2) + u"/…"_s; });
    static const QRegularExpression link(u"\\b(?:sgnl|tg|signalcaptcha|mxc|tsdevice)://?[^\\s\"'<>]+"_s);
    s = replaced(s, link, [this](const auto &m) { return named("link"_L1, m.captured()); });
    static const QRegularExpression mail(u"[\\w.%+-]+@[\\w-]+(?:\\.[\\w-]+)*\\.[A-Za-z]{2,}"_s);
    s = replaced(s, mail, [this](const auto &m) { return named("address"_L1, m.captured()); });
    static const QRegularExpression uuid(u"\\b[0-9a-fA-F]{8}-(?:[0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}\\b"_s);
    s = replaced(s, uuid, [this](const auto &m) { return named("id"_L1, m.captured().toLower()); });
    // the bridge's rooms, people and messages: !room:x, @person:x, $event
    static const QRegularExpression matrix(u"[!$][A-Za-z0-9_-]{8,}(?::[\\w.-]+)?|@[\\w.=/+-]+:[\\w.-]*kmessaging"_s);
    s = replaced(s, matrix, [this](const auto &m) {
        return m.captured().startsWith("@me:"_L1) ? m.captured() : named("id"_L1, m.captured());
    });
    // keys and tokens: long, letters and digits mixed; base64 has slashes, as
    // paths do, so what looks like a path stays
    static const QRegularExpression token(u"(?<![\\w/+])(?=[A-Za-z0-9+/_-]*[0-9])(?=[A-Za-z0-9+/_-]*[A-Za-z])[A-Za-z0-9+/_-]{24,}={0,2}"_s);
    s = replaced(s, token, [this](const auto &m) {
        const QString t = m.captured();
        static const QRegularExpression random(
            u"(?:^|/)(?:(?=[^/]*[0-9])(?=[^/]*[a-z])(?=[^/]*[A-Z])[^/]{8,}|(?=[^/]*[0-9])(?=[^/]*[A-Za-z])[^/]{20,})(?:/|$)"_s);
        return t.contains(u'/') && !random.match(t).hasMatch() ? t : named("token"_L1, t);
    });
    // phone numbers, and the ids that are long numbers (WhatsApp's and
    // Facebook's); with spaces only after a plus
    static const QRegularExpression phone(u"\\b0x[0-9a-fA-F]+\\b|\\+\\d[\\d ()-]{6,}\\d|(?<!\\d)\\d{8,}"_s);
    s = replaced(s, phone, [this](const auto &m) {
        QString digits = m.captured();
        if (digits.startsWith("0x"_L1)) // an address in memory
            return digits;
        digits.remove(QRegularExpression(u"\\D"_s));
        return named("number"_L1, digits);
    });
    return s;
}

QString Redactor::text(const QString &text) const
{
    QString out;
    out.reserve(text.size());
    for (const QStringView l : QStringView(text).split(u'\n')) {
        // (a line longer than any message of ours is somebody's data)
        out += l.size() > 4000 ? u"<a line of %1 characters>"_s.arg(l.size()) : line(l.toString());
        out += u'\n';
    }
    out.chop(1);
    return out;
}
