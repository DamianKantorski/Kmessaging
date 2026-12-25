// Emoji for the picker and for hints while typing: names and keywords in
// Polish and English (emojibase / CLDR), groups, search, recently used.
// The data (assets/emoji.json, ~1900 emoji) loads on first use.
#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>

class EmojiModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // -1: recently used; -2: all; otherwise a group id from `groups`
    Q_PROPERTY(int group READ group WRITE setGroup NOTIFY filterChanged)
    // non-empty: search across all groups instead
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY filterChanged)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY loaded)

public:
    enum Roles { EmojiRole = Qt::UserRole + 1, NameRole, ShortcodeRole };

    explicit EmojiModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int group() const { return m_group; }
    void setGroup(int g);
    QString query() const { return m_query; }
    void setQuery(const QString &q);
    // [{id, name, icon (a Breeze icon name)}]: recently used, all, the groups
    QVariantList groups() const;

    // the best few for a word being typed ("serce", "kot", "smile"):
    // [{emoji, name, shortcode}]. Exact keyword > keyword prefix > name prefix.
    Q_INVOKABLE QVariantList suggest(const QString &word, int max = 8) const;
    // the word at the end of text that hints would be for, or "" (too short,
    // inside a link, ...). For ":query" returns the part after the colon.
    Q_INVOKABLE QString hintWord(const QString &textBeforeCursor) const;
    Q_INVOKABLE void markUsed(const QString &emoji);

Q_SIGNALS:
    void filterChanged();
    void loaded();

private:
    struct Emoji {
        QString emoji;
        QString name;
        QString shortcode;
        QStringList keywords;
        int group = 0;
        // whether the font has it (asked once for each font)
        mutable signed char drawn = -1;
    };
    static bool shown(const Emoji &e);

    void ensureLoaded() const;
    void refilter();
    void computeRows();

    mutable bool m_loaded = false;
    mutable QList<Emoji> m_all;
    mutable QVariantList m_groups;
    QList<int> m_rows; // indexes into m_all, the current view
    QStringList m_recent;
    int m_group = -1;
    QString m_query;
};
