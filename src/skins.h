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

#include "skinscheme.h"
#include "zip.h"

class QWindow;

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
    // (no default parent: QML would make one of its own with it, a second
    // one, instead of asking create())
    explicit Skins(QObject *parent);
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
    using Scheme = skinscheme::Scheme;

    // The editor (SkinEditor.qml) works on a draft: a skin's colours by name
    // (docs/skins.md) as "#rrggbb", or "" where they are worked out, with
    // ownBubble, otherBubble, style (0 flat, 1 3D) and rounding.
    // One from a skin ("" the system's colours)
    Q_INVOKABLE QVariantMap draftOf(const QString &id) const;
    // every colour of a draft, the worked out ones too; and how readable it
    // is: readable (text), accentReadable, as contrasts (4.5 is enough)
    Q_INVOKABLE QVariantMap colorsOf(const QVariantMap &draft) const;
    // the whole app in a draft's colours, until endPreview() or another
    // skin is put on; nothing of it is saved
    Q_INVOKABLE void preview(const QVariantMap &draft);
    Q_INVOKABLE void endPreview();
    // a draft as an installed skin: its id, "" if refused (error). base: the
    // skin it began with, whose background and sound it keeps; replace: base
    // itself may be written over
    Q_INVOKABLE QString saveDraft(const QString &name, const QVariantMap &draft, const QString &base, bool replace);

    // while on, what changes of it is not told (Theme.qml, on Android)
    Q_INVOKABLE void hush(QObject *what, bool on) const { what->blockSignals(on); }

Q_SIGNALS:
    void changed();
    // the palette is another one
    void painted();
    void errorChanged();

#ifdef Q_OS_ANDROID
protected:
    // the controls' style has colours of the phone's own: each window gets the
    // app's, and what is in it takes them from there
    bool eventFilter(QObject *of, QEvent *e) override;
    void dress(QWindow *window);
#endif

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
    // a skin's files into its folder, in place of an older one
    bool place(const QString &id, const QList<zip::Entry> &files);
    static QJsonObject jsonOf(const QVariantMap &draft);

    static Skins *s_instance;
    QString m_active;
    QVariantMap m_before;   // Settings' and Sounds' look without a skin
    QString m_error;
    bool m_previewing = false;
    QVariantMap m_lookBefore;   // Settings' look, while a draft is on
    QString m_systemStyle;
    QPalette m_systemPalette;   // as it was when no skin was worn
};
