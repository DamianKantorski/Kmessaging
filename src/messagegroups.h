// A chat's messages with albums folded: photos and videos sent together are
// one entry, drawn as one bubble with a grid (MessageDelegate, kind "album").
//
//   View { id: rows; view: "messages"; ... }
//   MessageGroups { id: messages; source: rows; service: "whatsapp" }
//   ListView { model: messages }
//
// What counts as sent together:
//  - rows with the same album_key (Telegram's albums, the parts of one
//    Messenger or Instagram message), next to each other, from one sender;
//  - more than four photos and videos one under another, from one sender on
//    one day, without captions or replies, however they were sent;
//  - for WhatsApp, whose bridge does not say which photos made an album, four
//    are enough when each came within a minute of the one before -- what
//    WhatsApp's own apps fold.
//
// An album entry is its newest member's row (time, status) with body_case
// "album", album.items holding every member oldest first, the caption of the
// first member that has one, the reactions of all of them, and album_ids:
// what deleting it deletes. Anything else passes through unchanged.
//
// Kept in step with the source row by row rather than reset, so the list
// keeps its place when a message comes in or older ones load.
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>

class MessageGroups : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QAbstractItemModel *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString service READ service WRITE setService NOTIFY serviceChanged)
    // messages of which only a mark is left that they were deleted: left out
    Q_PROPERTY(bool hideDeleted READ hideDeleted WRITE setHideDeleted NOTIFY hideDeletedChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // my messages here that did not go out, oldest first (each file of an
    // album by itself)
    Q_PROPERTY(QStringList failedIds READ failedIds NOTIFY failedIdsChanged)
    // those still on their way, likewise
    Q_PROPERTY(QStringList pendingIds READ pendingIds NOTIFY pendingIdsChanged)

public:
    enum Roles { IdRole = Qt::UserRole + 1, ItemRole, IndexRole };

    explicit MessageGroups(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QAbstractItemModel *source() const { return m_source; }
    void setSource(QAbstractItemModel *s);
    QString service() const { return m_service; }
    void setService(const QString &s);
    bool hideDeleted() const { return m_hideDeleted; }
    void setHideDeleted(bool on);
    int count() const { return int(m_entries.size()); }
    QStringList failedIds() const { return m_failed; }
    QStringList pendingIds() const { return m_pending; }

    Q_INVOKABLE QVariantMap get(int row) const;
    // how an entry stands to its neighbours, as Seam flags: a number, which
    // stays the same for most when older ones load (rows compared in QML
    // were fetched and compared anew for every bubble)
    enum Seam {
        NewDay = 1,    // the first of its day
        Continued = 2, // goes on with the older one's run: the same sender, within five minutes
        GoesOn = 4,    // the newer one goes on with it
    };
    Q_ENUM(Seam)
    Q_INVOKABLE int seams(int row) const;
    // the entry a message is in, an album's member included; -1 if none
    Q_INVOKABLE int indexOf(const QString &id) const;
    // a message's row: an entry, a member folded into an album, or an
    // album's own item (Session's files of one message); {} if not here
    Q_INVOKABLE QVariantMap byId(const QString &id) const;
    // every photo and video in the loaded part of the chat, oldest first,
    // albums opened up: what the viewer steps through
    Q_INVOKABLE QVariantList media() const;

    // A bubble being deleted falls to dust first (MessageDelegate): held, its
    // entry stays as it was, whatever becomes of its messages.
    Q_INVOKABLE void hold(const QString &id);
    // what has become of a held entry's messages: "same", "gone", or
    // "revoked" (each leaves a mark that it was deleted, and marks are shown)
    Q_INVOKABLE QString fate(const QString &id) const;
    // The dust has settled: the entry goes as soon as its messages have; now,
    // if they are not to go after all.
    Q_INVOKABLE void release(const QString &id, bool now = false);

    // the grouping itself, for tests: which source rows make each entry
    static QList<QList<int>> groups(const QList<QVariantMap> &rows, bool whatsApp);

signals:
    void sourceChanged();
    void serviceChanged();
    void hideDeletedChanged();
    void countChanged();
    void failedIdsChanged();
    void pendingIdsChanged();
    // an entry held before is an ordinary one again, if it is still here
    void unheld(const QString &id);

private:
    struct Entry {
        QString id;
        QVariantMap item;
        QStringList members;
    };
    // an entry kept as it was; let go: once its messages are deleted
    struct Held {
        Entry entry;
        bool letGo = false;
    };
    QList<Entry> build() const;
    void keepHeld(QList<Entry> &next);
    QHash<QString, Held> m_held;
    // the network never answered: the message is still there, and shown
    QTimer m_heldTimeout;
    void refresh();
    void reset();

    QPointer<QAbstractItemModel> m_source;
    QString m_service;
    bool m_hideDeleted = false;
    void findUnsent();
    QList<Entry> m_entries;
    QStringList m_failed;
    QStringList m_pending;
    QList<QMetaObject::Connection> m_connections;
};
