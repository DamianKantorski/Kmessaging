// A problem report: what the user wrote, the system, and the logs of the app
// and of the bridge daemon, with what tells who is who taken out
// (report/redact.h). The app sends nothing by itself: it makes a file only
// the project can open (report/seal.h) and opens a new issue on GitHub, to
// which the user adds it.
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>

class BugReport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // built with the project's certificate (packaging/report-cert.pem);
    // without it a report can only be saved, readable
    Q_PROPERTY(bool canSeal READ canSeal CONSTANT)
    // all that goes in the file, as it goes
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(QString file READ file NOTIFY fileChanged)
    Q_PROPERTY(QString error READ error NOTIFY fileChanged)

public:
    using QObject::QObject;

    bool canSeal() const;
    QString text() const { return m_text; }
    QString file() const { return m_file; }
    QString error() const { return m_error; }

    // read the logs and the system now
    Q_INVOKABLE void collect(bool withLogs);
    // the file, encrypted, in the downloads folder; its path in `file`
    Q_INVOKABLE bool makeFile(const QString &description);
    // the same, readable, where the user says
    Q_INVOKABLE bool saveReadable(const QString &description, const QUrl &target);
    // a new issue in the browser, filled in; the user posts it
    Q_INVOKABLE void openIssue(const QString &description) const;

    static QString system();

Q_SIGNALS:
    void textChanged();
    void fileChanged();

private:
    QString whole(const QString &description) const;
    bool write(const QString &path, const QByteArray &data);
    QString m_text;
    QString m_file;
    QString m_error;
};
