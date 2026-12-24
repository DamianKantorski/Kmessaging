#include "cookies.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

QVariantMap cookiesFrom(const QString &pasted)
{
    QVariantMap out;
    const QString t = pasted.trimmed();
    // a JSON object of name: value
    if (t.startsWith(u'{')) {
        const QJsonObject o = QJsonDocument::fromJson(t.toUtf8()).object();
        for (auto it = o.begin(); it != o.end(); ++it)
            out.insert(it.key(), it.value().toString());
        return out;
    }
    // a cURL command (-b '...' or -H 'cookie: ...'), or the Cookie header
    // itself, or name=value; pairs
    QString header = t;
    static const QRegularExpression curlB(u"(?:-b|--cookie)\\s+(?:\\$)?'([^']*)'|(?:-b|--cookie)\\s+\"([^\"]*)\""_s);
    static const QRegularExpression curlH(u"-H\\s+(?:\\$)?'[Cc]ookie:\\s*([^']*)'|-H\\s+\"[Cc]ookie:\\s*([^\"]*)\""_s);
    auto m = curlB.match(t);
    if (!m.hasMatch())
        m = curlH.match(t);
    if (m.hasMatch())
        header = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
    else if (header.startsWith(u"cookie:"_s, Qt::CaseInsensitive))
        header = header.mid(7);
    for (const QString &part : header.split(u';', Qt::SkipEmptyParts)) {
        const qsizetype eq = part.indexOf(u'=');
        if (eq <= 0)
            continue;
        out.insert(part.left(eq).trimmed(), part.mid(eq + 1).trimmed());
    }
    return out;
}
