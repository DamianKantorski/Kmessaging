// SPDX-License-Identifier: GPL-3.0-or-later
#include "linkpreviews.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextDocumentFragment>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace
{
constexpr qint64 kMaxPage = 1024 * 1024; // enough for the <head> of any page
constexpr qint64 kMaxImage = 8 * 1024 * 1024;
constexpr int kThumbSide = 480;
constexpr int kMaxCache = 2000;

// a browser's agent gets the same page people see; Facebook and Instagram give
// their Open Graph tags to link-preview fetchers
QByteArray agentFor(const QString &host)
{
    if (host.endsWith("facebook.com"_L1) || host.endsWith("instagram.com"_L1) || host == "fb.watch"_L1)
        return "facebookexternalhit/1.1 (+http://www.facebook.com/externalhit_uatext.php)";
    return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0 Safari/537.36";
}

// the proxy the desktop is set up with, as a browser would use
class SystemProxy : public QNetworkProxyFactory
{
public:
    QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery &query) override
    {
        return systemProxyForQuery(query);
    }
};

bool isYouTube(const QString &host)
{
    return host == "youtu.be"_L1 || host == "youtube.com"_L1 || host.endsWith(".youtube.com"_L1);
}

QString decodeEntities(const QString &s)
{
    if (!s.contains(u'&'))
        return s;
    return QTextDocumentFragment::fromHtml(s).toPlainText();
}
}

LinkPreviews::LinkPreviews(QObject *parent)
    : QObject(parent)
{
    m_net.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    m_net.setTransferTimeout(10000);
    m_net.setProxyFactory(new SystemProxy);
    // what was fetched before
    QFile f(dir() + u"/index.json"_s);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = all.begin(); it != all.end(); ++it) {
            QVariantMap p = it.value().toObject().toVariantMap();
            const QString thumb = p.value(u"thumbnail_path"_s).toString();
            if (!thumb.isEmpty() && !QFile::exists(thumb))
                p.remove(u"thumbnail_path"_s);
            m_cache.insert(it.key(), p);
        }
    }
}

QString LinkPreviews::dir() const
{
    static const QString d = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/linkpreviews"_s;
    return d;
}

QString LinkPreviews::firstUrl(const QString &text)
{
    static const QRegularExpression re(u"https?://[^\\s<>\"'`]+"_s, QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch())
        return {};
    QString url = m.captured(0);
    // punctuation that ends a sentence, or a bracket that isn't the link's
    while (!url.isEmpty() && QStringLiteral(".,;:!?)]}*_~").contains(url.back())) {
        if (url.back() == u')' && url.count(u'(') >= url.count(u')'))
            break;
        url.chop(1);
    }
    return url;
}

bool LinkPreviews::knownSite(const QString &hostIn, const QStringList &own)
{
    static const QStringList sites = {
        u"youtube.com"_s, u"youtu.be"_s, u"facebook.com"_s, u"fb.watch"_s, u"instagram.com"_s,
        u"tiktok.com"_s, u"x.com"_s, u"twitter.com"_s, u"reddit.com"_s, u"redd.it"_s, u"vimeo.com"_s,
        u"spotify.com"_s, u"wikipedia.org"_s, u"github.com"_s,
    };
    const QString host = hostIn.toLower();
    for (const QStringList *list : {&sites, &own})
        for (const QString &s : *list)
            if (host == s || host.endsWith(u'.' + s))
                return true;
    return false;
}

QVariantMap LinkPreviews::forText(const QString &text, int mode, const QStringList &sites)
{
    if (mode <= 0)
        return {};
    const QString url = firstUrl(text);
    if (url.isEmpty())
        return {};
    const QUrl u(url);
    if (!u.isValid() || u.host().isEmpty() || (mode == 1 && !knownSite(u.host(), sites)))
        return {};
    const auto it = m_cache.constFind(url);
    if (it != m_cache.cend())
        return it.value();
    if (!m_running.contains(url))
        fetch(url);
    return {};
}

void LinkPreviews::fetch(const QString &url)
{
    m_running.insert(url);
    const QUrl u(url);
    QUrl target = u;
    const bool youtube = isYouTube(u.host());
    if (youtube) {
        // the video's title and picture without loading YouTube's page
        target = QUrl(u"https://www.youtube.com/oembed"_s);
        QUrlQuery q;
        q.addQueryItem(u"url"_s, QString::fromLatin1(u.toEncoded()));
        q.addQueryItem(u"format"_s, u"json"_s);
        target.setQuery(q);
    }
    QNetworkRequest req(target);
    req.setRawHeader("User-Agent", agentFor(u.host()));
    req.setRawHeader("Accept-Language", "pl,en;q=0.8");
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxPage)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, youtube] {
        reply->deleteLater();
        const QByteArray data = reply->readAll();
        QVariantMap p;
        if (youtube) {
            const QJsonObject o = QJsonDocument::fromJson(data).object();
            if (!o.value("title"_L1).toString().isEmpty()) {
                p.insert(u"title"_s, o.value("title"_L1).toString());
                p.insert(u"description"_s, o.value("author_name"_L1).toString());
                p.insert(u"site_name"_s, u"YouTube"_s);
                p.insert(u"image"_s, o.value("thumbnail_url"_L1).toString());
            }
        } else if (!data.isEmpty()) {
            p = parseHtml(data, reply->url());
        }
        if (p.value(u"title"_s).toString().isEmpty()) {
            finish(url, {}); // nothing to show: remembered, not asked again
            return;
        }
        QVariantMap preview{{u"url"_s, url},
                            {u"host"_s, p.value(u"site_name"_s).toString().isEmpty() ? QUrl(url).host()
                                                                                     : p.value(u"site_name"_s)},
                            {u"title"_s, p.value(u"title"_s)},
                            {u"description"_s, p.value(u"description"_s)}};
        const QString image = p.value(u"image"_s).toString();
        if (image.isEmpty())
            finish(url, preview);
        else
            fetchImage(image, preview);
    });
}

void LinkPreviews::fetchImage(const QString &imageUrl, QVariantMap preview)
{
    const QString url = preview.value(u"url"_s).toString();
    QNetworkRequest req{QUrl(imageUrl)};
    req.setRawHeader("User-Agent", agentFor(QUrl(url).host()));
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxImage)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, preview]() mutable {
        reply->deleteLater();
        QImage img;
        if (reply->error() == QNetworkReply::NoError && img.loadFromData(reply->readAll())) {
            if (img.width() > kThumbSide || img.height() > kThumbSide)
                img = img.scaled(kThumbSide, kThumbSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QDir().mkpath(dir());
            const QString path = dir() + u'/'
                + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex()) + u".jpg"_s;
            if (img.convertToFormat(QImage::Format_RGB32).save(path, "JPG", 85)) {
                preview.insert(u"thumbnail_path"_s, path);
                preview.insert(u"thumbnail_width"_s, img.width());
                preview.insert(u"thumbnail_height"_s, img.height());
            }
        }
        finish(url, preview);
    });
}

void LinkPreviews::finish(const QString &url, const QVariantMap &preview)
{
    m_running.remove(url);
    if (m_cache.size() >= kMaxCache)
        m_cache.clear(); // a simple bound; the pictures stay for the next time
    m_cache.insert(url, preview);
    ++m_revision;
    Q_EMIT revisionChanged();
    save();
}

void LinkPreviews::save()
{
    QJsonObject all;
    for (auto it = m_cache.cbegin(); it != m_cache.cend(); ++it)
        all.insert(it.key(), QJsonObject::fromVariantMap(it.value()));
    QDir().mkpath(dir());
    QFile f(dir() + u"/index.json"_s);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
}

QVariantMap LinkPreviews::parseHtml(const QByteArray &htmlBytes, const QUrl &base)
{
    // the head is enough, and the tags are in it
    QString html = QString::fromUtf8(htmlBytes.left(kMaxPage));
    const qsizetype body = html.indexOf("<body"_L1, 0, Qt::CaseInsensitive);
    if (body > 0)
        html.truncate(body);
    static const QRegularExpression meta(u"<meta\\b[^>]*>"_s, QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression attr(u"([a-zA-Z:_-]+)\\s*=\\s*(\"([^\"]*)\"|'([^']*)')"_s);
    QHash<QString, QString> tags;
    for (auto it = meta.globalMatch(html); it.hasNext();) {
        const QString tag = it.next().captured(0);
        QString key, content;
        for (auto a = attr.globalMatch(tag); a.hasNext();) {
            const QRegularExpressionMatch m = a.next();
            const QString name = m.captured(1).toLower();
            const QString value = m.captured(3).isNull() ? m.captured(4) : m.captured(3);
            if (name == "property"_L1 || name == "name"_L1)
                key = value.toLower();
            else if (name == "content"_L1)
                content = value;
        }
        if (!key.isEmpty() && !content.isEmpty() && !tags.contains(key))
            tags.insert(key, decodeEntities(content).trimmed());
    }
    QString title = tags.value(u"og:title"_s, tags.value(u"twitter:title"_s));
    if (title.isEmpty()) {
        static const QRegularExpression t(u"<title[^>]*>([\\s\\S]*?)</title>"_s, QRegularExpression::CaseInsensitiveOption);
        title = decodeEntities(t.match(html).captured(1)).simplified();
    }
    QString image = tags.value(u"og:image"_s, tags.value(u"og:image:url"_s, tags.value(u"twitter:image"_s)));
    if (!image.isEmpty())
        image = base.resolved(QUrl(image)).toString();
    return {{u"title"_s, title},
            {u"description"_s, tags.value(u"og:description"_s, tags.value(u"description"_s))},
            {u"site_name"_s, tags.value(u"og:site_name"_s)},
            {u"image"_s, image}};
}
