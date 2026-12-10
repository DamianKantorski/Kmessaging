// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Previews of links that came without one from the sender's app: fetched
// here (the page's Open Graph tags, YouTube's oEmbed), kept on disk. Fetching
// tells the site your IP address, so Settings.linkPreviews decides: 0 never,
// 1 known sites only, 2 any site.
class LinkPreviews : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // goes up whenever a fetch finishes, so bindings ask again
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit LinkPreviews(QObject *parent = nullptr);

    int revision() const { return m_revision; }

    // the preview of the first link in text, in the shape of a LinkPreview row
    // ({url, host, title, description, thumbnail_path}), or empty; starts
    // fetching it if mode allows and it isn't known yet
    // (with mode 1, sites also counts as known: host names of the user's)
    Q_INVOKABLE QVariantMap forText(const QString &text, int mode, const QStringList &sites = {});

    static QString firstUrl(const QString &text);
    static bool knownSite(const QString &host, const QStringList &sites = {});
    // Open Graph (and <title>) of an HTML page: title, description, image, site_name
    static QVariantMap parseHtml(const QByteArray &html, const QUrl &base);

Q_SIGNALS:
    void revisionChanged();

private:
    void fetch(const QString &url);
    void fetchImage(const QString &url, QVariantMap preview);
    void finish(const QString &url, const QVariantMap &preview);
    void save();
    QString dir() const;

    QNetworkAccessManager m_net;
    QHash<QString, QVariantMap> m_cache; // url -> preview ({} = nothing to show)
    QSet<QString> m_running;
    int m_revision = 0;
};
