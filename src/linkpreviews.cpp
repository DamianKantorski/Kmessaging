// SPDX-License-Identifier: GPL-3.0-or-later
#include "linkpreviews.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxyFactory>
#include <QHostAddress>
#include <QAbstractSocket>
#include <QSaveFile>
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
constexpr int kMaxRedirects = 5;
constexpr int kMaxRunning = 8;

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

bool LinkPreviews::safeUrl(const QUrl &url)
{
    if (!url.isValid() || (url.scheme() != u"http"_s && url.scheme() != u"https"_s)
        || url.host().isEmpty() || !url.userInfo().isEmpty())
        return false;

    QString host = url.host().toLower();
    if (host.endsWith(u'.'))
        host.chop(1); // "localhost." is localhost too
    if (host == u"localhost"_s || host.endsWith(u".localhost"_s) || host.endsWith(u".local"_s)
        || host.endsWith(u".internal"_s) || host.endsWith(u".lan"_s) || host == u"home.arpa"_s
        || host.endsWith(u".home.arpa"_s))
        return false;

    QHostAddress address;
    if (!address.setAddress(host))
        // hostnames are resolved by the network stack; local-name suffixes are
        // blocked above, and a name of one word ("router") is the local network's
        return host.contains(u'.');

    const auto in = [&address](const char *subnet) {
        const auto parsed = QHostAddress::parseSubnet(QString::fromLatin1(subnet));
        return address.isInSubnet(parsed.first, parsed.second);
    };
    if (address.protocol() == QAbstractSocket::IPv4Protocol) {
        static constexpr const char *blocked[] = {
            "0.0.0.0/8", "10.0.0.0/8", "100.64.0.0/10", "127.0.0.0/8", "169.254.0.0/16",
            "172.16.0.0/12", "192.0.0.0/24", "192.0.2.0/24", "192.168.0.0/16",
            "198.18.0.0/15", "198.51.100.0/24", "203.0.113.0/24", "224.0.0.0/4", "240.0.0.0/4"
        };
        for (const char *range : blocked)
            if (in(range))
                return false;
    } else {
        static constexpr const char *blocked[] = {"::/128", "::1/128", "::ffff:0:0/96", "fc00::/7", "fe80::/10",
                                                   "fec0::/10", "ff00::/8", "2001:db8::/32"};
        for (const char *range : blocked)
            if (in(range))
                return false;
    }
    return true;
}

LinkPreviews::LinkPreviews(QObject *parent)
    : QObject(parent)
{
    // redirects are followed by get(), each one checked: a public page must
    // not send a preview fetch into localhost or a private network
    m_net.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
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
    if (!safeUrl(u) || (mode == 1 && !knownSite(u.host(), sites)))
        return {};
    const auto it = m_cache.constFind(url);
    if (it != m_cache.cend())
        return it.value();
    if (!m_running.contains(url) && !m_queued.contains(url)) {
        if (m_running.size() < kMaxRunning)
            fetch(url);
        else {
            m_queue.enqueue(url);
            m_queued.insert(url);
        }
    }
    return {};
}

void LinkPreviews::fetch(const QString &url)
{
    m_queued.remove(url);
    m_running.insert(url);
    const QUrl u(url);
    if (!safeUrl(u)) {
        finish(url, {});
        return;
    }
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
    get(target, agentFor(u.host()), kMaxPage, [this, url, youtube](QNetworkReply *reply) {
        if (!reply) {
            finish(url, {}); // sent somewhere it may not go
            return;
        }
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
    const QUrl target(imageUrl);
    if (!safeUrl(target)) {
        finish(url, preview);
        return;
    }
    get(target, agentFor(QUrl(url).host()), kMaxImage, [this, url, preview](QNetworkReply *reply) mutable {
        QImage img;
        if (reply && reply->error() == QNetworkReply::NoError && img.loadFromData(reply->readAll())) {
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

void LinkPreviews::get(const QUrl &target, const QByteArray &agent, qint64 limit,
                       const std::function<void(QNetworkReply *)> &done, int hops)
{
    QNetworkRequest req(target);
    req.setRawHeader("User-Agent", agent);
    req.setRawHeader("Accept-Language", "pl,en;q=0.8");
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, limit](qint64 got, qint64) {
        if (got > limit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, agent, limit, done, hops] {
        reply->deleteLater();
        const QUrl to = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (to.isEmpty()) {
            done(reply);
            return;
        }
        const QUrl next = reply->url().resolved(to);
        if (hops >= kMaxRedirects || !safeUrl(next)) {
            done(nullptr);
            return;
        }
        get(next, agent, limit, done, hops + 1);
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
    Q_EMIT previewReady(url);
    save();
    while (m_running.size() < kMaxRunning && !m_queue.isEmpty()) {
        const QString next = m_queue.dequeue();
        m_queued.remove(next);
        if (!m_cache.contains(next) && !m_running.contains(next))
            fetch(next);
    }
}

void LinkPreviews::save()
{
    QJsonObject all;
    for (auto it = m_cache.cbegin(); it != m_cache.cend(); ++it)
        all.insert(it.key(), QJsonObject::fromVariantMap(it.value()));
    QDir().mkpath(dir());
    QSaveFile f(dir() + u"/index.json"_s);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
        f.commit();
    }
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
