// A problem report: what the user wrote, the system, and the logs of the app
// and of the bridge daemon, with what tells who is who taken out
// (report/redact.h), encrypted so that only the project can open it
// (report/seal.h). It goes, on a click and never by itself, to the project's
// server (report-server/), or as a file that the user adds to an issue on
// GitHub or to an e-mail.
#pragma once

#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>

class QNetworkAccessManager;

class BugReport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // built with the project's certificate (packaging/report-cert.pem);
    // without it a report can only be saved, readable
    Q_PROPERTY(bool canSeal READ canSeal CONSTANT)
    // built with the server's address (packaging/report-server.txt) too
    Q_PROPERTY(bool canSend READ canSend CONSTANT)
    Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)
    // the number the last one sent got; empty until then
    Q_PROPERTY(QString sentId READ sentId NOTIFY sendingChanged)
    Q_PROPERTY(QString sendError READ sendError NOTIFY sendingChanged)
    // where reports go by e-mail
    Q_PROPERTY(QString address READ address CONSTANT)
    // all that goes in the file, as it goes
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(QString file READ file NOTIFY fileChanged)
    Q_PROPERTY(QString error READ error NOTIFY fileChanged)

public:
    using QObject::QObject;

    bool canSeal() const;
    bool canSend() const;
    bool sending() const { return m_reply; }
    QString sentId() const { return m_sentId; }
    QString sendError() const { return m_sendError; }
    QString address() const;
    QString text() const { return m_text; }
    QString file() const { return m_file; }
    QString error() const { return m_error; }

    // read the logs and the system now
    Q_INVOKABLE void collect(bool withLogs);
    // to the project's server, encrypted
    Q_INVOKABLE void send(const QString &description);
    // what sentId and sendError say no longer holds (the text changed)
    Q_INVOKABLE void forgetSent();
    // the file, encrypted, in the downloads folder; its path in `file`
    Q_INVOKABLE bool makeFile(const QString &description);
    // the same, readable, where the user says
    Q_INVOKABLE bool saveReadable(const QString &description, const QUrl &target);
    // a new issue in the browser, filled in; the user posts it
    Q_INVOKABLE void openIssue(const QString &description) const;

    // a new message in the mail program, filled in; false when there is none
    Q_INVOKABLE bool openMail(const QString &description) const;

    static QString system();

Q_SIGNALS:
    void textChanged();
    void fileChanged();
    void sendingChanged();

private:
    QString whole(const QString &description) const;
    // empty, with the reason, when it can't be done
    QByteArray sealed(const QString &description, QString *why) const;
    void onSent(QNetworkReply *reply);
    bool write(const QString &path, const QByteArray &data);
    QNetworkAccessManager *m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    QString m_sentId;
    QString m_sendError;
    QString m_text;
    QString m_file;
    QString m_error;
};
