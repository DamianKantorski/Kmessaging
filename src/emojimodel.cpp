#include "emojimodel.h"

#include "emojifont.h"
#include "settings.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>

namespace {
constexpr int kRecentMax = 40;

QSettings store()
{
    return QSettings(QStringLiteral("kmessaging"), QStringLiteral("settings"));
}

// the group names, by emojibase group id (2 is skin tone components, unused)
const char *const kGroupNames[] = {
    QT_TRANSLATE_NOOP("EmojiModel", "Smileys & emotion"), QT_TRANSLATE_NOOP("EmojiModel", "People & body"), "",
    QT_TRANSLATE_NOOP("EmojiModel", "Animals & nature"),  QT_TRANSLATE_NOOP("EmojiModel", "Food & drink"),
    QT_TRANSLATE_NOOP("EmojiModel", "Travel & places"),   QT_TRANSLATE_NOOP("EmojiModel", "Activities"),
    QT_TRANSLATE_NOOP("EmojiModel", "Objects"),           QT_TRANSLATE_NOOP("EmojiModel", "Symbols"),
    QT_TRANSLATE_NOOP("EmojiModel", "Flags"),
};

// a Breeze icon per group for the picker's side bar, as Plasma's own picker
QString groupIcon(int id)
{
    static const char *icons[] = {"preferences-desktop-emoticons-symbolic", "user-symbolic", "",
                                  "animal-symbolic", "food-symbolic", "globe-symbolic",
                                  "games-highscores-symbolic", "headphones-symbolic", "love-symbolic",
                                  "flag-symbolic"};
    return (id >= 0 && id < int(std::size(icons))) ? QString::fromLatin1(icons[id]) : QString();
}
} // namespace

EmojiModel::EmojiModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_recent = store().value(QStringLiteral("recentEmoji")).toStringList();
    // an empty "recent" isn't much of a first view: all of them
    if (m_recent.isEmpty())
        m_group = -2;
    // other emoji, other gaps
    if (Settings *s = Settings::instance())
        connect(s, &Settings::ownEmojiChanged, this, [this] {
            for (const Emoji &e : std::as_const(m_all))
                e.drawn = -1;
            refilter();
        });
}

bool EmojiModel::shown(const Emoji &e)
{
    if (e.drawn < 0)
        e.drawn = emojifont::drawn(e.emoji);
    return e.drawn;
}

void EmojiModel::ensureLoaded() const
{
    if (m_loaded)
        return;
    m_loaded = true;
    QFile f(QStringLiteral(":/emoji/emoji.json"));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    m_groups.append(QVariantMap{{QStringLiteral("id"), -1},
                                {QStringLiteral("name"), tr("Recently used")},
                                {QStringLiteral("icon"), QStringLiteral("document-open-recent-symbolic")}});
    m_groups.append(QVariantMap{{QStringLiteral("id"), -2},
                                {QStringLiteral("name"), tr("All")},
                                {QStringLiteral("icon"), QStringLiteral("view-list-icons-symbolic")}});
    for (const auto &g : root.value(QStringLiteral("groups")).toArray()) {
        const QJsonObject o = g.toObject();
        const int id = o.value(QStringLiteral("id")).toInt();
        const QString name = (id >= 0 && id < int(std::size(kGroupNames))) ? tr(kGroupNames[id]) : QString();
        m_groups.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), name},
                                    {QStringLiteral("icon"), groupIcon(id)}});
    }
    // names in Polish where the UI is Polish, English elsewhere
    const QString nameKey = QLocale().language() == QLocale::Polish ? QStringLiteral("p") : QStringLiteral("n");
    const QJsonArray all = root.value(QStringLiteral("emoji")).toArray();
    m_all.reserve(all.size());
    for (const auto &v : all) {
        const QJsonObject o = v.toObject();
        Emoji e;
        e.emoji = o.value(QStringLiteral("e")).toString();
        e.name = o.value(nameKey).toString();
        e.shortcode = o.value(QStringLiteral("s")).toString();
        e.keywords = o.value(QStringLiteral("k")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        e.group = o.value(QStringLiteral("g")).toInt();
        m_all.append(std::move(e));
    }
    // first use happens inside rowCount(): no reset signals from here
    const_cast<EmojiModel *>(this)->computeRows();
    QMetaObject::invokeMethod(const_cast<EmojiModel *>(this), &EmojiModel::loaded, Qt::QueuedConnection);
}

int EmojiModel::rowCount(const QModelIndex &parent) const
{
    ensureLoaded();
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant EmojiModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Emoji &e = m_all.at(m_rows.at(index.row()));
    switch (role) {
    case EmojiRole: return e.emoji;
    case NameRole: return e.name;
    case ShortcodeRole: return e.shortcode;
    }
    return {};
}

QHash<int, QByteArray> EmojiModel::roleNames() const
{
    return {{EmojiRole, "emoji"}, {NameRole, "name"}, {ShortcodeRole, "shortcode"}};
}

QVariantList EmojiModel::groups() const
{
    ensureLoaded();
    return m_groups;
}

void EmojiModel::setGroup(int g)
{
    if (m_group == g && m_query.isEmpty())
        return;
    m_group = g;
    m_query.clear();
    refilter();
}

void EmojiModel::setQuery(const QString &q)
{
    const QString t = q.trimmed().toLower();
    if (m_query == t)
        return;
    m_query = t;
    refilter();
}

void EmojiModel::refilter()
{
    if (!m_loaded)
        return;
    beginResetModel();
    computeRows();
    endResetModel();
    Q_EMIT filterChanged();
}

void EmojiModel::computeRows()
{
    m_rows.clear();
    if (!m_query.isEmpty()) {
        // the same ranking as hints, but all of it
        const QVariantList hits = suggest(m_query, 400);
        QHash<QString, int> byEmoji;
        for (int i = 0; i < m_all.size(); ++i)
            byEmoji.insert(m_all.at(i).emoji, i);
        for (const QVariant &h : hits)
            m_rows.append(byEmoji.value(h.toMap().value(QStringLiteral("emoji")).toString()));
    } else if (m_group == -1) {
        for (const QString &r : std::as_const(m_recent))
            for (int i = 0; i < m_all.size(); ++i)
                if (m_all.at(i).emoji == r) {
                    if (shown(m_all.at(i)))
                        m_rows.append(i);
                    break;
                }
    } else {
        // -2: all of them (but skin tone components, group 2)
        for (int i = 0; i < m_all.size(); ++i)
            if ((m_group == -2 ? m_all.at(i).group != 2 : m_all.at(i).group == m_group) && shown(m_all.at(i)))
                m_rows.append(i);
    }
}

QVariantList EmojiModel::suggest(const QString &word, int max) const
{
    ensureLoaded();
    const QString w = word.trimmed().toLower();
    if (w.isEmpty())
        return {};
    struct Hit {
        int score;
        int index;
    };
    QList<Hit> hits;
    for (int i = 0; i < m_all.size(); ++i) {
        const Emoji &e = m_all.at(i);
        int score = 0;
        if (e.shortcode == w)
            score = 100;
        for (const QString &k : e.keywords) {
            if (k == w)
                score = std::max(score, 90);
            else if (k.startsWith(w))
                score = std::max(score, 60 - std::min(20, int(k.size() - w.size())));
        }
        if (!score && e.name.toLower().contains(w))
            score = 30;
        if (!score)
            continue;
        // what you use often comes first among equals
        const int recent = int(m_recent.indexOf(e.emoji));
        if (recent >= 0)
            score += 10 - std::min(9, recent / 4);
        hits.append({score, i});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    QVariantList out;
    for (const Hit &h : std::as_const(hits)) {
        if (out.size() >= max)
            break;
        const Emoji &e = m_all.at(h.index);
        if (!shown(e))
            continue;
        out.append(QVariantMap{{QStringLiteral("emoji"), e.emoji}, {QStringLiteral("name"), e.name},
                               {QStringLiteral("shortcode"), e.shortcode}});
    }
    return out;
}

QString EmojiModel::hintWord(const QString &before) const
{
    // the run of letters (and _ + -) right before the cursor
    int i = int(before.size());
    while (i > 0) {
        const QChar c = before.at(i - 1);
        if (c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('+') || c == QLatin1Char('-'))
            --i;
        else
            break;
    }
    const QString word = before.mid(i);
    const bool colon = i > 0 && before.at(i - 1) == QLatin1Char(':')
                       && (i == 1 || before.at(i - 2).isSpace());
    if (colon)
        return word.size() >= 1 ? QLatin1Char(':') + word : QString();
    // a word in a link or an address isn't one to decorate
    const int lastSpace = int(before.lastIndexOf(QRegularExpression(QStringLiteral("\\s"))));
    const QString token = before.mid(lastSpace + 1);
    if (token.contains(QLatin1String("://")) || token.contains(QLatin1Char('@')) || token.contains(QLatin1Char('/')))
        return {};
    return word.size() >= 3 ? word : QString();
}

void EmojiModel::markUsed(const QString &emoji)
{
    m_recent.removeAll(emoji);
    m_recent.prepend(emoji);
    while (m_recent.size() > kRecentMax)
        m_recent.removeLast();
    store().setValue(QStringLiteral("recentEmoji"), m_recent);
    if (m_group == -1 && m_query.isEmpty())
        refilter();
}
