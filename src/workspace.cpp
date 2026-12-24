#include "workspace.h"

#include "accountdirs.h"

#include "service.h"

#include <QSettings>
#include <QVariantList>

#include <algorithm>
#include <cmath>

namespace {
QSettings settings()
{
    return QSettings(QStringLiteral("kmessaging"), accountdirs::workspace());
}
} // namespace

// ---------------------------------------------------------------- PaneModel

QVariant PaneModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_chats.size())
        return {};
    const QString &id = m_chats.at(index.row());
    switch (role) {
    case Qt::UserRole + 1: return id;
    case Qt::UserRole + 2: return id == m_focus;
    case Qt::UserRole + 3: return index.row();
    }
    return {};
}

QHash<int, QByteArray> PaneModel::roleNames() const
{
    return {{Qt::UserRole + 1, "chatId"}, {Qt::UserRole + 2, "focused"}, {Qt::UserRole + 3, "paneIndex"}};
}

void PaneModel::sync(const QStringList &chats, const QString &focus, bool sameTab)
{
    if (!sameTab) {
        beginResetModel();
        m_chats = chats;
        m_focus = focus;
        endResetModel();
        return;
    }
    // drop what's gone
    for (int i = int(m_chats.size()) - 1; i >= 0; --i) {
        if (!chats.contains(m_chats.at(i))) {
            beginRemoveRows({}, i, i);
            m_chats.removeAt(i);
            endRemoveRows();
        }
    }
    // add what's new, in its place
    for (int i = 0; i < chats.size(); ++i) {
        if (!m_chats.contains(chats.at(i))) {
            const int at = std::min(i, int(m_chats.size()));
            beginInsertRows({}, at, at);
            m_chats.insert(at, chats.at(i));
            endInsertRows();
        }
    }
    // the same chats in another order: rare, a reset is fine
    if (m_chats != chats) {
        beginResetModel();
        m_chats = chats;
        m_focus = focus;
        endResetModel();
        return;
    }
    if (m_focus != focus) {
        const int was = int(m_chats.indexOf(m_focus));
        m_focus = focus;
        const int now = int(m_chats.indexOf(focus));
        if (was >= 0)
            Q_EMIT dataChanged(index(was), index(was), {Qt::UserRole + 2});
        if (now >= 0)
            Q_EMIT dataChanged(index(now), index(now), {Qt::UserRole + 2});
    }
}

// ---------------------------------------------------------------- Workspace

Workspace::Workspace(QObject *parent)
    : QAbstractListModel(parent)
    , m_panes(new PaneModel(this))
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(500);
    connect(&m_saveTimer, &QTimer::timeout, this, &Workspace::save);
    load();
}

Workspace::~Workspace()
{
    if (m_saveTimer.isActive())
        save();
}

int Workspace::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_tabs.size());
}

QVariant Workspace::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_tabs.size())
        return {};
    const Tab &t = m_tabs.at(index.row());
    switch (role) {
    case TabIdRole: return QString::number(t.id);
    case ChatsRole: return t.chats;
    case FocusRole: return t.focus;
    case IsCurrentRole: return index.row() == m_current;
    case SizeRole: return int(t.chats.size());
    }
    return {};
}

QHash<int, QByteArray> Workspace::roleNames() const
{
    return {{TabIdRole, "tabId"}, {ChatsRole, "chats"}, {FocusRole, "focusChat"},
            {IsCurrentRole, "isCurrent"}, {SizeRole, "size"}};
}

QStringList Workspace::currentChats() const
{
    return m_current >= 0 ? m_tabs.at(m_current).chats : QStringList();
}

QString Workspace::focusChat() const
{
    return m_current >= 0 ? m_tabs.at(m_current).focus : QString();
}

void Workspace::setFocusChat(const QString &chatId)
{
    if (m_current < 0)
        return;
    Tab &t = m_tabs[m_current];
    if (t.focus == chatId || !t.chats.contains(chatId))
        return;
    t.focus = chatId;
    tabChanged(m_current);
    syncPanes();
    Q_EMIT focusChatChanged();
    scheduleSave();
}

QAbstractListModel *Workspace::panes() const
{
    return m_panes;
}

void Workspace::setSidebarCollapsed(bool c)
{
    if (m_sidebarCollapsed == c)
        return;
    m_sidebarCollapsed = c;
    Q_EMIT sidebarCollapsedChanged();
    scheduleSave();
}

Workspace::Tab Workspace::newTab(const QStringList &chats)
{
    Tab t;
    t.id = m_nextId++;
    t.chats = chats;
    t.focus = chats.value(0);
    return t;
}

void Workspace::insertTab(int at, const Tab &t)
{
    at = std::clamp(at, 0, int(m_tabs.size()));
    beginInsertRows({}, at, at);
    m_tabs.insert(at, t);
    endInsertRows();
    if (m_current >= at)
        ++m_current;
    Q_EMIT countChanged();
}

void Workspace::removeTabAt(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    const bool wasCurrent = index == m_current;
    beginRemoveRows({}, index, index);
    m_tabs.removeAt(index);
    endRemoveRows();
    Q_EMIT countChanged();
    if (m_tabs.isEmpty()) {
        setCurrent(-1, true);
    } else if (wasCurrent) {
        // like a browser: the tab to the right, or the last one
        setCurrent(std::min(index, int(m_tabs.size()) - 1), true);
    } else if (m_current > index) {
        --m_current;
        Q_EMIT currentChanged();
    }
}

void Workspace::removeChatFromTab(int index, const QString &chatId)
{
    Tab &t = m_tabs[index];
    const int pos = int(t.chats.indexOf(chatId));
    if (pos < 0)
        return;
    if (t.chats.size() == 1) {
        removeTabAt(index);
        return;
    }
    t.chats.removeAt(pos);
    if (t.focus == chatId)
        t.focus = t.chats.value(std::min(pos, int(t.chats.size()) - 1));
    tabChanged(index);
    if (index == m_current) {
        syncPanes();
        Q_EMIT currentChatsChanged();
        Q_EMIT focusChatChanged();
    }
}

void Workspace::setCurrent(int index, bool force)
{
    if (index == m_current && !force)
        return;
    const int old = m_current;
    m_current = index;
    if (old >= 0 && old < m_tabs.size())
        tabChanged(old);
    if (index >= 0)
        tabChanged(index);
    m_panes->sync(currentChats(), focusChat(), false);
    Q_EMIT currentChanged();
    Q_EMIT currentChatsChanged();
    Q_EMIT focusChatChanged();
    scheduleSave();
}

void Workspace::tabChanged(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    const QModelIndex mi = this->index(index);
    Q_EMIT dataChanged(mi, mi);
}

void Workspace::syncPanes()
{
    m_panes->sync(currentChats(), focusChat(), true);
}

void Workspace::openChat(const QString &chatId)
{
    if (chatId.isEmpty())
        return;
    const int at = indexOfChat(chatId);
    if (at >= 0) {
        Tab &t = m_tabs[at];
        if (t.focus != chatId) {
            t.focus = chatId;
            tabChanged(at);
        }
        if (at == m_current) {
            syncPanes();
            Q_EMIT focusChatChanged();
            scheduleSave();
        } else {
            setCurrent(at);
        }
        return;
    }
    const int pos = m_current + 1;
    insertTab(pos, newTab({chatId}));
    setCurrent(pos);
}

void Workspace::openBeside(const QString &chatId)
{
    if (chatId.isEmpty())
        return;
    if (m_current < 0) {
        openChat(chatId);
        return;
    }
    if (m_tabs.at(m_current).chats.contains(chatId)) {
        setFocusChat(chatId);
        return;
    }
    if (m_tabs.at(m_current).chats.size() >= kMaxPerTab) {
        Q_EMIT groupFull();
        return;
    }
    const quint64 currentId = m_tabs.at(m_current).id;
    // out of wherever it was
    const int was = indexOfChat(chatId);
    if (was >= 0)
        removeChatFromTab(was, chatId);
    // the current tab may have moved
    int cur = -1;
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs.at(i).id == currentId)
            cur = i;
    if (cur < 0) {
        openChat(chatId);
        return;
    }
    if (cur != m_current)
        setCurrent(cur);
    Tab &t = m_tabs[cur];
    t.chats.append(chatId);
    t.focus = chatId;
    tabChanged(cur);
    syncPanes();
    Q_EMIT currentChatsChanged();
    Q_EMIT focusChatChanged();
    scheduleSave();
}

void Workspace::activateTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    setCurrent(index);
}

void Workspace::nextTab()
{
    if (m_tabs.size() > 1)
        setCurrent((m_current + 1) % int(m_tabs.size()));
}

void Workspace::previousTab()
{
    if (m_tabs.size() > 1)
        setCurrent((m_current - 1 + int(m_tabs.size())) % int(m_tabs.size()));
}

void Workspace::closeTab(int index)
{
    removeTabAt(index);
    scheduleSave();
}

void Workspace::closeOtherTabs(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    const Tab keep = m_tabs.at(index);
    beginResetModel();
    m_tabs = {keep};
    endResetModel();
    Q_EMIT countChanged();
    setCurrent(0, true);
}

void Workspace::closeChat(const QString &chatId)
{
    const int at = indexOfChat(chatId);
    if (at >= 0)
        removeChatFromTab(at, chatId);
    scheduleSave();
}

void Workspace::closeCurrent()
{
    if (m_current < 0)
        return;
    const Tab &t = m_tabs.at(m_current);
    if (t.chats.size() > 1)
        closeChat(t.focus);
    else
        closeTab(m_current);
}

void Workspace::detachChat(const QString &chatId)
{
    const int at = indexOfChat(chatId);
    if (at < 0 || m_tabs.at(at).chats.size() < 2)
        return;
    const quint64 fromId = m_tabs.at(at).id;
    removeChatFromTab(at, chatId);
    int from = -1;
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs.at(i).id == fromId)
            from = i;
    const int pos = from + 1;
    insertTab(pos, newTab({chatId}));
    setCurrent(pos);
}

void Workspace::splitTab(int index)
{
    if (index < 0 || index >= m_tabs.size() || m_tabs.at(index).chats.size() < 2)
        return;
    const QStringList chats = m_tabs.at(index).chats;
    const QString focus = m_tabs.at(index).focus;
    m_tabs[index].chats = {chats.first()};
    m_tabs[index].focus = chats.first();
    tabChanged(index);
    for (int i = 1; i < chats.size(); ++i)
        insertTab(index + i, newTab({chats.at(i)}));
    setCurrent(index + int(chats.indexOf(focus)), true);
}

bool Workspace::mergeTabs(int from, int into)
{
    if (from == into || from < 0 || into < 0 || from >= m_tabs.size() || into >= m_tabs.size())
        return false;
    if (m_tabs.at(into).chats.size() + m_tabs.at(from).chats.size() > kMaxPerTab) {
        Q_EMIT groupFull();
        return false;
    }
    const quint64 intoId = m_tabs.at(into).id;
    Tab moved = m_tabs.at(from);
    removeTabAt(from);
    int target = -1;
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs.at(i).id == intoId)
            target = i;
    Tab &t = m_tabs[target];
    t.chats += moved.chats;
    t.focus = moved.focus;
    tabChanged(target);
    setCurrent(target, true);
    return true;
}

void Workspace::moveTab(int from, int to)
{
    if (from < 0 || from >= m_tabs.size())
        return;
    to = std::clamp(to, 0, int(m_tabs.size()) - 1);
    if (from == to)
        return;
    // Qt's beginMoveRows wants the row the item lands before
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    const quint64 currentId = m_current >= 0 ? m_tabs.at(m_current).id : 0;
    m_tabs.move(from, to);
    endMoveRows();
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs.at(i).id == currentId)
            m_current = i;
    for (int i = 0; i < m_tabs.size(); ++i)
        tabChanged(i);
    Q_EMIT currentChanged();
    scheduleSave();
}

void Workspace::reset()
{
    if (!m_tabs.isEmpty()) {
        beginResetModel();
        m_tabs.clear();
        endResetModel();
        Q_EMIT countChanged();
        setCurrent(-1, true);
    }
    m_drafts.clear();
    scheduleSave();
}

void Workspace::resetService(const QString &service)
{
    QStringList chats;
    for (int i = 0; i < count(); ++i)
        for (const QString &id : chatsOf(i))
            if (Service::nameForId(id) == service)
                chats << id;
    for (const QString &id : std::as_const(chats))
        closeChat(id);
    for (auto it = m_drafts.begin(); it != m_drafts.end();) {
        if (Service::nameForId(it.key()) == service)
            it = m_drafts.erase(it);
        else
            ++it;
    }
    scheduleSave();
}

void Workspace::replaceChat(const QString &oldId, const QString &newId)
{
    const int at = indexOfChat(oldId);
    if (at < 0)
        return;
    if (indexOfChat(newId) >= 0) {
        closeChat(oldId);
        return;
    }
    Tab &t = m_tabs[at];
    t.chats[t.chats.indexOf(oldId)] = newId;
    if (t.focus == oldId)
        t.focus = newId;
    if (m_drafts.contains(oldId))
        m_drafts.insert(newId, m_drafts.take(oldId));
    tabChanged(at);
    if (at == m_current) {
        m_panes->sync(currentChats(), focusChat(), false);
        Q_EMIT currentChatsChanged();
        Q_EMIT focusChatChanged();
    }
    scheduleSave();
}

int Workspace::indexOfChat(const QString &chatId) const
{
    for (int i = 0; i < m_tabs.size(); ++i)
        if (m_tabs.at(i).chats.contains(chatId))
            return i;
    return -1;
}

bool Workspace::isShown(const QString &chatId) const
{
    return m_current >= 0 && m_tabs.at(m_current).chats.contains(chatId);
}

QStringList Workspace::chatsOf(int index) const
{
    return (index >= 0 && index < m_tabs.size()) ? m_tabs.at(index).chats : QStringList();
}

QString Workspace::draft(const QString &chatId) const
{
    return m_drafts.value(chatId);
}

void Workspace::setDraft(const QString &chatId, const QString &text)
{
    if (chatId.isEmpty() || m_drafts.value(chatId) == text)
        return;
    if (text.isEmpty())
        m_drafts.remove(chatId);
    else
        m_drafts.insert(chatId, text);
    scheduleSave();
}

int Workspace::columnsFor(int n, double width, double minPaneWidth) const
{
    if (n <= 1 || minPaneWidth <= 0)
        return 1;
    const int fit = std::max(1, int(std::floor(width / minPaneWidth)));
    const int cols = std::min(n, fit);
    // balance the rows: 5 panes in 3 columns is 3+2, but 4 in 3 is 2+2
    const int rows = (n + cols - 1) / cols;
    return (n + rows - 1) / rows;
}

void Workspace::scheduleSave()
{
    m_saveTimer.start();
}

void Workspace::save() const
{
    // tabs are not kept: chat ids belong to one login of one account, and a
    // tab restored after a re-login points at nothing. Drafts are kept (they
    // only show when that chat is opened again) and cleared on logout.
    QSettings s = settings();
    s.setValue(QStringLiteral("sidebarCollapsed"), m_sidebarCollapsed);
    QVariantMap drafts;
    for (auto it = m_drafts.cbegin(); it != m_drafts.cend(); ++it)
        drafts.insert(it.key(), it.value());
    s.setValue(QStringLiteral("drafts"), drafts);
}

void Workspace::load()
{
    QSettings s = settings();
    // left by 0.2.0, which restored tabs
    s.remove(QStringLiteral("tabs"));
    s.remove(QStringLiteral("current"));
    m_sidebarCollapsed = s.value(QStringLiteral("sidebarCollapsed"), false).toBool();
    const QVariantMap drafts = s.value(QStringLiteral("drafts")).toMap();
    for (auto it = drafts.cbegin(); it != drafts.cend(); ++it)
        m_drafts.insert(it.key(), it.value().toString());
    m_panes->sync(currentChats(), focusChat(), false);
}
