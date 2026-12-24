// Skins: the app's colours, independent of the desktop's colour scheme, with
// bubbles, a chat background and a notification sound to go with them.
// Some are built in (assets/skins); others are files the user installs,
// .kmskin (a ZIP with skin.json: docs/skins.md) or KDE colour schemes
// (.colors). A skin is data only: nothing in it runs, and of a colour scheme
// only the colours are taken over.
//
// Putting one on sets the look in Settings and Sounds, which can be changed
// on top of it as before; what they held before the first skin is kept and
// comes back when skins are turned off.
#pragma once

#include <QColor>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPalette>
#include <QQmlEngine>
#include <QVariant>

class Skins : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // the skin worn, "" for the system's colours
    Q_PROPERTY(QString active READ active WRITE setActive NOTIFY changed)
    // [{id, name, author, version, description, builtin, window, view, text,
    //   accent, own, other}], the colours for a small picture of it; the
    //   system's own look first, with an empty id
    Q_PROPERTY(QVariantList skins READ skins NOTIFY changed)
    // why the last install or export failed
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit Skins(QObject *parent = nullptr);
    ~Skins() override;
    static Skins *create(QQmlEngine *, QJSEngine *);

    QString active() const { return m_active; }
    void setActive(const QString &id);
    QVariantList skins() const;
    QString error() const { return m_error; }

    // a .kmskin or .colors file into the data folder; its id, "" if refused.
    // One of the same id is replaced
    Q_INVOKABLE QString install(const QString &path);
    Q_INVOKABLE void remove(const QString &id);
    // the look at the moment (colours, bubbles, background, sound) as a .kmskin
    Q_INVOKABLE bool exportCurrent(const QString &path, const QString &name);

    // a colour scheme as KDE's .colors files have it: group -> key -> value
    using Scheme = QMap<QString, QMap<QString, QString>>;

Q_SIGNALS:
    void changed();
    void errorChanged();

private:
    struct Skin {
        QString id;
        QString dir;    // with its files; a ":/" one is built in
        QJsonObject json;
        Scheme scheme;
        bool isValid() const { return !id.isEmpty(); }
    };
    Skin load(const QString &id) const;
    static Scheme schemeOf(const QJsonObject &json, const QByteArray &colorsFile);
    // colours, icons, window frame; invalid: the system's
    void applyColors(const Skin &skin);
    void pickIcons(bool skinned, bool dark);
    // bubbles, background and sound
    void applyLook(const Skin &skin);
    bool fail(const QString &why);

    static Skins *s_instance;
    QString m_active;
    QVariantMap m_before;   // Settings' and Sounds' look without a skin
    QString m_error;
    QString m_systemIcons;
    QString m_systemStyle;
    QPalette m_systemPalette;   // as it was when no skin was worn
};
