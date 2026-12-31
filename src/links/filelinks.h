// Files sent as a link: uploaded to Gofile (https://gofile.io/api) without an
// account, and the link goes into the chat as a message. For what a network
// won't take, a file too large mostly. Locked in an archive first if asked
// (sealed.h): Gofile can read what it is given, and so can whoever has the link.
//
// Gofile makes a guest account for each upload: one is not told from another
// as the same person's. Its token is kept here, the only key to delete the
// files again; Gofile deletes them itself after ten days without a download.
//
// Files sent once are not sent again: known by what is in them (SHA-256), their
// link goes into the chat, once Gofile says that they are still there.
#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class QNetworkReply;

class FileLinks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // chat id -> {name, fraction (0-1, -1 unknown), index, count, stage
    // ("check", "lock", "pack", "upload")}; as Outbox.preparing
    Q_PROPERTY(QVariantMap sending READ sending NOTIFY sendingChanged)
    // what was sent and not deleted since, newest first: {id, name, link,
    // password, ms}
    Q_PROPERTY(QVariantList sent READ sent NOTIFY sentChanged)

public:
    enum Lock { Open = 0, SevenZip = 1, Zip = 2 };
    Q_ENUM(Lock)

    explicit FileLinks(QObject *parent = nullptr);
    ~FileLinks() override;

    QVariantMap sending() const { return m_sending; }
    QVariantList sent() const;

    // the files, and a message with text and their link once they are there;
    // level: sealed::Level, how small to pack them (without a lock in a .zip,
    // when it makes them smaller at all). options: {tellPassword: the password
    // in the message too, ownPassword: the user's, not one made here, reuse:
    // the link of the same files sent before}
    Q_INVOKABLE void send(const QString &chatId, const QStringList &paths, const QString &text, const QString &replyTo,
                          int lock, const QString &password, int level, const QVariantMap &options);
    // drops a chat's, waiting or on their way
    Q_INVOKABLE void cancel(const QString &chatId);
    Q_INVOKABLE QString newPassword() const;
    // off Gofile's servers, and off the list
    Q_INVOKABLE void remove(const QString &id);
    // off the list only
    Q_INVOKABLE void forget(const QString &id);

    // the message with a link
    static QString message(const QString &text, const QString &name, qint64 size, const QString &link, const QString &password);

Q_SIGNALS:
    void sendingChanged();
    void sentChanged();
    void failed(const QString &chatId, const QString &message);
    // they were on Gofile already: that link went into the chat
    void reused(const QString &name);
    // the link is in the chat without its password: that is for its sender
    void passwordToTell(const QString &name, const QString &password);

private:
    struct Job {
        QString chatId, text, replyTo, password;
        QStringList files;
        int lock = Open, level = 0;
        bool tellPassword = false, ownPassword = false, reuse = true, cancelled = false;
        QString name;       // what is sent, for people
        qint64 size = 0;    // of the files themselves
        QString archive;    // ours to delete
        // Gofile's
        QStringList upload;
        int at = 0;
        QString token, folder, link;
        QStringList ids;    // of the files there
        QString sum;        // of what is in the files
    };
    struct Sent {
        QString id; // Gofile's folder
        QString token, link, name, password;
        qint64 ms = 0;
        // to know them again: what is in them, Gofile's ids, the lock; and how
        // the message calls them
        QString sum;
        QStringList files;
        int lock = Open;
        QString shown;
        qint64 size = 0;
    };

    void next();
    void check();
    void lookBack();
    void stillThere(const QString &id, QStringList files);
    void prepare();
    void lockUp();
    void uploadNext();
    void uploaded(QNetworkReply *reply);
    void finish();
    void say(const QString &shown, qint64 size);
    void end(const QString &error = {});
    void erase(const QString &folder, const QString &token, const std::function<void(bool ok, const QString &error)> &done);
    void show(const QString &stage, double fraction);
    void load();
    void save() const;

    QList<Job> m_queue;
    std::unique_ptr<Job> m_job;
    std::shared_ptr<std::atomic_bool> m_cancel;
    QPointer<QNetworkReply> m_reply;
    QNetworkAccessManager m_net;
    QVariantMap m_sending;
    QList<Sent> m_sent;
};
