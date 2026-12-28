// A live view of the daemon as a QML list model.
//
//   View { view: "chats"; params: ({filter: "CHAT_FILTER_ALL"}); limit: 500 }
//   View { service: "telegram"; view: "chats"; ... }
//
// The service is the one named, or else the one the params' chat_id or
// message_id belongs to (service.h), WhatsApp by default.
//
// Each row exposes `rowId` and `item` (the upsert's item arm as a map).
// Object views (connection, login, self, chat, ...) expose `object`.
#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QQmlEngine>
#include <QQmlParserStatus>
#include <QSet>

namespace whatevr::v2 {
class ViewUpdate;
}

class Service;

class View : public QAbstractListModel, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)

    Q_PROPERTY(QString service READ service WRITE setService NOTIFY serviceChanged)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(QVariantMap params READ params WRITE setParams NOTIFY paramsChanged)
    Q_PROPERTY(int limit READ limit WRITE setLimit NOTIFY limitChanged)
    Q_PROPERTY(bool descending READ descending WRITE setDescending NOTIFY descendingChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(bool exhausted READ exhausted NOTIFY readyChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QVariantMap object READ object NOTIFY objectChanged)
    Q_PROPERTY(QString anchorId READ anchorId NOTIFY anchorIdChanged)
    // the window the daemon keeps: limit plus every extend, and whether one is out
    Q_PROPERTY(int windowSize READ windowSize NOTIFY readyChanged)
    Q_PROPERTY(bool extending READ extending NOTIFY readyChanged)

public:
    enum Roles { IdRole = Qt::UserRole + 1, ItemRole, IndexRole };

    explicit View(QObject *parent = nullptr);
    ~View() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void classBegin() override {}
    void componentComplete() override;

    QString service() const { return m_service; }
    void setService(const QString &s);
    QString view() const { return m_view; }
    void setView(const QString &v);
    QVariantMap params() const { return m_params; }
    void setParams(const QVariantMap &p);
    int limit() const { return m_limit; }
    void setLimit(int l);
    bool descending() const { return m_desc; }
    void setDescending(bool d);
    bool enabled() const { return m_enabled; }
    void setEnabled(bool e);
    bool ready() const { return m_ready; }
    bool exhausted() const { return m_exhausted; }
    int count() const { return int(m_rows.size()); }
    QVariantMap object() const;
    QString anchorId() const { return m_anchorId; }
    int windowSize() const { return m_window; }
    bool extending() const { return m_extending; }

    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE QVariantMap byId(const QString &id) const;
    Q_INVOKABLE int indexOf(const QString &id) const;
    // chats: unread messages over rows that aren't muted (a marked-unread chat
    // counts one), done here so QML doesn't build a JS object per row
    Q_INVOKABLE int unreadTotal() const;
    Q_INVOKABLE void extendOlder(int count = 50);
    Q_INVOKABLE void extendNewer(int count = 50);

    // from Client
    void subscribed(quint64 sub, const QString &anchorId);
    void subscribeFailed(const QString &code, const QString &message);
    virtual void applyUpdate(const whatevr::v2::ViewUpdate &u);

protected:
    // whether the service can feed this view now
    virtual bool reachable(const Service *s) const;
    // where this view's rows come from now
    Service *source() const;

Q_SIGNALS:
    void serviceChanged();
    void viewChanged();
    void paramsChanged();
    void limitChanged();
    void descendingChanged();
    void enabledChanged();
    void readyChanged();
    void countChanged();
    void objectChanged();
    void anchorIdChanged();
    // a row folded into another (a person seen by phone and lid)
    void replaced(const QString &oldId, const QString &newId);
    // one daemon change is about to be applied / was applied
    void aboutToUpdate();
    void updated();
    void rowInserted(const QString &id, const QVariantMap &item);
    void rowRemoved(const QString &id);
    // the daemon refused the subscription; code is the ErrorCode name
    // ("ERROR_CODE_NOT_FOUND" for a chat it doesn't have)
    void failed(const QString &code, const QString &message);
    void rowUpdated(const QString &id, const QVariantMap &item);

private:
    struct Row {
        QString id;
        QByteArray sort;
        QVariantMap item;
    };

    void resubscribe();
    void onServiceConnectedChanged();
    void dropSubscription();
    int lowerBound(const QByteArray &sort, const QString &id) const;
    bool before(const Row &a, const QByteArray &sort, const QString &id) const;
    int find(const QString &id) const;

    QString m_service;
    // the service the live subscription is with
    // gone first on quit (main() deletes the services before the engine)
    QPointer<Service> m_subService;
    QString m_view;
    QVariantMap m_params;
    int m_limit = 0;
    bool m_desc = false;
    bool m_enabled = true;
    bool m_complete = false;
    bool m_ready = false;
    bool m_exhausted = false;
    quint64 m_sub = 0;
    QString m_anchorId;
    int m_window = 0;
    bool m_extending = false;
    QList<Row> m_rows;
    QHash<QString, QByteArray> m_sortOf;
    QSet<QString> m_stale;
    bool m_hadStale = false;
};
