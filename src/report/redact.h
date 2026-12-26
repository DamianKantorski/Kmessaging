// What tells who someone is, out of a log: phone numbers, the networks' ids,
// addresses, tokens, names. Each becomes a short made-up name that is the same
// all through one report, so that it can still be followed who did what, and
// another in the next one.
#pragma once

#include <QByteArray>
#include <QString>

class Redactor
{
public:
    Redactor(); // a secret of its own
    explicit Redactor(const QByteArray &secret) : m_secret(secret) { }
    QString line(const QString &text) const;
    // a whole file, line by line
    QString text(const QString &text) const;

private:
    QString named(QLatin1StringView kind, const QString &what) const;
    QByteArray m_secret;
};
