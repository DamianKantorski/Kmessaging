// The window's arrangement of chats, browser style: tabs, and in each tab
// one or more chats side by side (a group). All of the rules live here; QML
// only draws what this says and calls back into it.
//
// Workspace is the list of tabs (one row per tab). Workspace.panes is the
// list of chats in the current tab, kept with precise inserts and removes so
// a pane that stays is never rebuilt.
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QQmlEngine>
#include <QTimer>

class PaneModel;

class Workspace : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE activateTab NOTIFY currentChanged)
    Q_PROPERTY(QStringList currentChats READ currentChats NOTIFY currentChatsChanged)
    Q_PROPERTY(QString focusChat READ focusChat WRITE setFocusChat NOTIFY focusChatChanged)
    Q_PROPERTY(QAbstractListModel *panes READ panes CONSTANT)
    Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY sidebarCollapsedChanged)
    Q_PROPERTY(int maxPerTab READ maxPerTab CONSTANT)

public:
    enum Roles { TabIdRole = Qt::UserRole + 1, ChatsRole, FocusRole, IsCurrentRole, SizeRole };

    explicit Workspace(QObject *parent = nullptr);
    ~Workspace() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_tabs.size()); }
    int currentIndex() const { return m_current; }
    QStringList currentChats() const;
    QString focusChat() const;
    void setFocusChat(const QString &chatId);
    QAbstractListModel *panes() const;
    bool sidebarCollapsed() const { return m_sidebarCollapsed; }
    void setSidebarCollapsed(bool c);
    int maxPerTab() const { return kMaxPerTab; }

    // a chat already open anywhere is brought forward, otherwise it gets a
    // new tab right after the current one
    Q_INVOKABLE void openChat(const QString &chatId);
    // into the current tab, beside what's there (moved out of any other tab)
    Q_INVOKABLE void openBeside(const QString &chatId);
    Q_INVOKABLE void activateTab(int index);
    Q_INVOKABLE void nextTab();
    Q_INVOKABLE void previousTab();
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void closeOtherTabs(int index);
    // out of its tab; the tab goes when it was the last chat in it
    Q_INVOKABLE void closeChat(const QString &chatId);
    // the focused chat, or the whole tab when it holds one
    Q_INVOKABLE void closeCurrent();
    // out of a group into a tab of its own, right after
    Q_INVOKABLE void detachChat(const QString &chatId);
    // every chat of a group into its own tab
    Q_INVOKABLE void splitTab(int index);
    // all chats of tab `from` join tab `into` (up to maxPerTab)
    Q_INVOKABLE bool mergeTabs(int from, int into);
    // reorder; `to` is the final position
    Q_INVOKABLE void moveTab(int from, int to);
    // logged out: no tab, group or draft may carry over to the next account
    Q_INVOKABLE void reset();
    // closes one service's chats and drops their drafts (its account logged out)
    Q_INVOKABLE void resetService(const QString &service);
    // a person seen by phone and lid folded into one id
    Q_INVOKABLE void replaceChat(const QString &oldId, const QString &newId);

    Q_INVOKABLE int indexOfChat(const QString &chatId) const;
    Q_INVOKABLE bool isShown(const QString &chatId) const;
    Q_INVOKABLE QStringList chatsOf(int index) const;

    // composer text that survives switching tabs and restarts
    Q_INVOKABLE QString draft(const QString &chatId) const;
    Q_INVOKABLE void setDraft(const QString &chatId, const QString &text);

    // grid for n panes in a width: columns so no pane is narrower than
    // minPaneWidth, rows to hold the rest
    Q_INVOKABLE int columnsFor(int n, double width, double minPaneWidth) const;

Q_SIGNALS:
    void countChanged();
    void currentChanged();
    void currentChatsChanged();
    void focusChatChanged();
    void sidebarCollapsedChanged();
    // refused: a group is full
    void groupFull();

private:
    struct Tab {
        quint64 id = 0;
        QStringList chats;
        QString focus;
    };
    static constexpr int kMaxPerTab = 6;

    Tab newTab(const QStringList &chats);
    void insertTab(int at, const Tab &t);
    void removeTabAt(int index);
    void removeChatFromTab(int index, const QString &chatId);
    void setCurrent(int index, bool force = false);
    void tabChanged(int index);
    void syncPanes();
    void scheduleSave();
    void load();
    void save() const;

    QList<Tab> m_tabs;
    int m_current = -1;
    quint64 m_nextId = 1;
    bool m_sidebarCollapsed = false;
    QHash<QString, QString> m_drafts;
    PaneModel *m_panes = nullptr;
    QTimer m_saveTimer;
};

// the chats of the current tab, one row each, role "chatId" and "focused"
class PaneModel : public QAbstractListModel
{
    Q_OBJECT
public:
    explicit PaneModel(QObject *parent) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_chats.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    // bring the rows to `chats` with the fewest inserts/removes
    void sync(const QStringList &chats, const QString &focus, bool sameTab);

private:
    QStringList m_chats;
    QString m_focus;
};
