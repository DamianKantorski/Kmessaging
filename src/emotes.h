// Sets of emotes to send with one click, in every network: the user adds one
// by its address on 7tv.app, or the Gadu-Gadu one with a button. None come
// with the app: the pictures are other people's, fetched to this computer
// (the data folder's emotes/<set>/) when asked for.
//
// Sent as an animated sticker on WhatsApp (WebP) and Telegram (WebM), as a
// GIF (a PNG when it doesn't move) elsewhere: only those reach the other side
// as pictures that move. In a sticker the emote is small, in the middle of an
// empty 512x512: other apps draw it about as big as an emoji too. The files
// carry its size (a mark), so that this app, here and on the other side,
// draws it without the emptiness around (shape()).
#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariant>

class QNetworkAccessManager;
class QNetworkReply;

class Emotes : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // [{id, name, count, cover}], the oldest first; cover: a file url
    Q_PROPERTY(QVariantList sets READ sets NOTIFY setsChanged)
    // the Gadu-Gadu set is there already
    Q_PROPERTY(bool hasGaduGadu READ hasGaduGadu NOTIFY setsChanged)
    // a set is being fetched, how far (0 to 1), and why the last one failed
    Q_PROPERTY(bool busy READ busy NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY progressChanged)

public:
    explicit Emotes(QObject *parent = nullptr);

    QVariantList sets() const;
    bool hasGaduGadu() const;
    bool busy() const { return !m_id.isEmpty(); }
    double progress() const;
    QString error() const { return m_error; }

    // a set by its address on 7tv.app (or its id); setAdded when it is there.
    // One added before is brought up to date
    Q_INVOKABLE void add(const QString &address);
    Q_INVOKABLE void addGaduGadu();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void remove(const QString &set);
    // [{id, name, source, animated, width, height}] whose name has `search` in it
    Q_INVOKABLE QVariantList emotes(const QString &set, const QString &search = {}) const;
    // a message's picture that is an emote: {width, height} in 7TV's pixels (a
    // face is 128 high) and canvas, the side of the square it is in the
    // middle of (0: it fills the file); {} for any other picture
    Q_INVOKABLE QVariantMap shape(const QString &path, const QString &kind) const;
    Q_INVOKABLE void send(const QString &chatId, const QString &set, const QString &emote, const QString &replyTo);

Q_SIGNALS:
    void setsChanged();
    void setAdded(const QString &set);
    void progressChanged();
    void failed(const QString &chatId, const QString &message);

private:
    struct Emote {
        QString id;
        QString name;
        QString file;    // its name in the set's folder
        bool animated = false;
        int width = 0;
        int height = 0;
    };
    struct Set {
        QString id;
        QString name;
        QList<Emote> emotes;
    };
    static Set load(const QString &id);
    const Set &set(const QString &id) const;
    QNetworkReply *get(const QUrl &url);
    void gotList(const QByteArray &json);
    void fetchNext();
    void finish(const QString &error);
    void deliver(const QString &chatId, const QString &path, const Emote &e, const QString &replyTo, bool sticker);

    mutable QHash<QString, Set> m_loaded;
    mutable QHash<QString, QVariantMap> m_shapes;
    // the one being fetched
    QString m_id;
    Set m_set;
    QList<int> m_queue;
    int m_running = 0, m_done = 0, m_missing = 0;
    QHash<QNetworkReply *, int> m_replies;
    QString m_error;
    QNetworkAccessManager *m_net = nullptr;
};
