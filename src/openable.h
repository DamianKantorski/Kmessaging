// Which links of a message may be opened. They are the sender's: one to a file
// or a network share would have this computer run what is there (Windows), and
// one with a made-up scheme start any program that has taken it.
#pragma once

#include <QStringList>
#include <QUrl>

inline bool openable(const QUrl &url)
{
    if (!url.isValid())
        return false;
    const QString scheme = url.scheme(); // (lower case already)
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
        return !url.host().isEmpty();
    static const QStringList others{QStringLiteral("mailto"), QStringLiteral("tel"), QStringLiteral("tg"), QStringLiteral("geo")};
    return others.contains(scheme);
}
