// The app's own preferences (Ustawienia): chat wallpaper, text size, UI
// scale, bubble colours, spell checking and emoji hints. Kept in
// ~/.config/kmessaging/settings.conf. QML binds to these and asks for the
// derived values (font sizes, text colour on a bubble) instead of computing.
#pragma once

#include <QColor>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QWindow>

class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // wallpaper: "none", one of the built-in ids, or "custom" (customBackground)
    Q_PROPERTY(QString background READ background WRITE setBackground NOTIFY backgroundChanged)
    // the service whose chats the list shows: "whatsapp" or "telegram"
    Q_PROPERTY(QString currentService READ currentService WRITE setCurrentService NOTIFY currentServiceChanged)
    Q_PROPERTY(QString customBackground READ customBackground WRITE setCustomBackground NOTIFY backgroundChanged)
    Q_PROPERTY(QUrl backgroundSource READ backgroundSource NOTIFY backgroundChanged)
    Q_PROPERTY(bool backgroundTiled READ backgroundTiled NOTIFY backgroundChanged)
    // an own picture: repeated as tiles (true) or filling the pane, cropped
    Q_PROPERTY(bool customTiled READ customTiled WRITE setCustomTiled NOTIFY backgroundChanged)
    // the decode width for a tile: 0 = as is, or a cap for a huge own picture
    Q_PROPERTY(int tileDecodeWidth READ tileDecodeWidth NOTIFY backgroundChanged)
    // the width a built-in tile is drawn at, in logical pixels (0 for an own
    // picture, drawn at its own size): half the artwork's pixels, so it stays
    // sharp at 2x scaling
    Q_PROPERTY(int tileLogicalWidth READ tileLogicalWidth NOTIFY backgroundChanged)
    Q_PROPERTY(double backgroundOpacity READ backgroundOpacity WRITE setBackgroundOpacity NOTIFY backgroundChanged)

    // networks with a background of their own: {service: {background,
    // customBackground, customTiled, backgroundOpacity}}; the others have
    // the one above. Binds to every change of any background
    Q_PROPERTY(QVariantMap serviceBackgrounds READ serviceBackgrounds NOTIFY backgroundChanged)

    // chat text, as a factor of the system font; and the pixel sizes it gives
    Q_PROPERTY(double fontScale READ fontScale WRITE setFontScale NOTIFY fontScaleChanged)
    Q_PROPERTY(int chatPixelSize READ chatPixelSize NOTIFY fontScaleChanged)
    // the app font's size, in points
    Q_PROPERTY(double basePointSize READ basePointSize NOTIFY fontScaleChanged)
    Q_PROPERTY(int chatSmallPixelSize READ chatSmallPixelSize NOTIFY fontScaleChanged)
    Q_PROPERTY(int chatJumboPixelSize READ chatJumboPixelSize NOTIFY fontScaleChanged)
    // the chat list's text, the same way
    Q_PROPERTY(bool ownEmoji READ ownEmoji WRITE setOwnEmoji NOTIFY ownEmojiChanged)
    Q_PROPERTY(bool ownEmojiAvailable READ ownEmojiAvailable CONSTANT)
    Q_PROPERTY(double listFontScale READ listFontScale WRITE setListFontScale NOTIFY listFontScaleChanged)
    Q_PROPERTY(int listPixelSize READ listPixelSize NOTIFY listFontScaleChanged)
    Q_PROPERTY(int listSmallPixelSize READ listSmallPixelSize NOTIFY listFontScaleChanged)
    // the icons over the chat list, as a factor of the usual size
    Q_PROPERTY(double headerIconScale READ headerIconScale WRITE setHeaderIconScale NOTIFY headerIconScaleChanged)

    // the whole window's zoom (Ctrl+wheel, Ctrl +/-/0)
    Q_PROPERTY(double uiScale READ uiScale WRITE setUiScale NOTIFY uiScaleChanged)

    // bubble colours; invalid = follow the colour scheme
    Q_PROPERTY(QColor ownBubble READ ownBubble WRITE setOwnBubble NOTIFY bubblesChanged)
    Q_PROPERTY(QColor otherBubble READ otherBubble WRITE setOtherBubble NOTIFY bubblesChanged)

    // the disk the app may fill with what it can fetch again (its cache,
    // Telegram's files), in MB; 0: no limit (Storage keeps it)
    Q_PROPERTY(int cacheLimitMb READ cacheLimitMb WRITE setCacheLimitMb NOTIFY cacheLimitChanged)
    Q_PROPERTY(bool spellcheck READ spellcheck WRITE setSpellcheck NOTIFY typingChanged)
    // guess the language of each sentence: Sonnet loads the dictionary of
    // every installed language to do it (hundreds of MB), so off by default
    Q_PROPERTY(bool spellAutoLanguage READ spellAutoLanguage WRITE setSpellAutoLanguage NOTIFY typingChanged)
    // start with the desktop session, in the tray (Autostart)
    Q_PROPERTY(bool autostart READ autostart WRITE setAutostart NOTIFY autostartChanged)
    // set when the last change couldn't be made
    Q_PROPERTY(QString autostartError READ autostartError NOTIFY autostartChanged)
    // the sender's picture beside a bubble, as Adium did:
    // 0 none, 1 the others', 2 the others' and mine
    Q_PROPERTY(int bubbleAvatars READ bubbleAvatars WRITE setBubbleAvatars NOTIFY bubblesChanged)
    // the default quality of photos and videos sent (Outbox::Quality):
    // 0 Standard, 1 HD, 2 Original
    // several photos and videos at once go as an album
    // how fast a deleted bubble falls to dust: 1 as the system's animations
    // what moves in the interface (Motion.qml): at all, and how many times
    // faster than usual
    Q_PROPERTY(bool animations READ animations WRITE setAnimations NOTIFY animationsChanged)
    Q_PROPERTY(double animationSpeed READ animationSpeed WRITE setAnimationSpeed NOTIFY animationsChanged)
    Q_PROPERTY(double dustSpeed READ dustSpeed WRITE setDustSpeed NOTIFY dustSpeedChanged)
    // no "This message was deleted" in the chats
    // a click on a notification: the linked chat its chat is in, if any
    Q_PROPERTY(bool notificationsToLinked READ notificationsToLinked WRITE setNotificationsToLinked NOTIFY notificationsToLinkedChanged)
    // files as a link (FileLinks): how it works has been read; locked with
    // FileLinks.Lock, and the password in the message, as the last time
    // Android: received pictures and films go to the phone's gallery too, those
    // from galleryFrom on (ms; the day the app came, not all the history)
    Q_PROPERTY(bool saveToGallery MEMBER m_saveToGallery WRITE setSaveToGallery NOTIFY saveToGalleryChanged)
    Q_PROPERTY(double galleryFrom MEMBER m_galleryFrom CONSTANT)
    // Android: the phone's own switch for work in the background was told of
    Q_PROPERTY(bool backgroundExplained MEMBER m_backgroundExplained WRITE setBackgroundExplained NOTIFY backgroundExplainedChanged)
    Q_PROPERTY(bool linksExplained READ linksExplained WRITE setLinksExplained NOTIFY linksChanged)
    Q_PROPERTY(int linkLock READ linkLock WRITE setLinkLock NOTIFY linksChanged)
    // how small they are packed (sealed::Level); and what was sent before is
    // not sent again
    Q_PROPERTY(int linkLevel READ linkLevel WRITE setLinkLevel NOTIFY linksChanged)
    Q_PROPERTY(bool linkReuse READ linkReuse WRITE setLinkReuse NOTIFY linksChanged)
    Q_PROPERTY(bool linkTellPassword READ linkTellPassword WRITE setLinkTellPassword NOTIFY linksChanged)
    Q_PROPERTY(bool hideDeleted READ hideDeleted WRITE setHideDeleted NOTIFY hideDeletedChanged)
    Q_PROPERTY(bool groupMedia READ groupMedia WRITE setGroupMedia NOTIFY groupMediaChanged)
    Q_PROPERTY(int mediaQuality READ mediaQuality WRITE setMediaQuality NOTIFY mediaQualityChanged)
    // previews of links that came without one: 0 never, 1 known sites (YouTube,
    // Facebook, ...), 2 every link. Fetching tells the site your IP address.
    Q_PROPERTY(int linkPreviews READ linkPreviews WRITE setLinkPreviews NOTIFY linkPreviewsChanged)
    // sites of your own added to the known ones (host names, e.g. "news.ycombinator.com")
    Q_PROPERTY(QStringList linkPreviewSites READ linkPreviewSites NOTIFY linkPreviewsChanged)
    // bubbles: 0 flat, 1 3D (shaded, with a shine and a shadow)
    Q_PROPERTY(int bubbleStyle READ bubbleStyle WRITE setBubbleStyle NOTIFY bubblesChanged)
    // how round a bubble's corners are, in its text's heights (0.2 to 1.25)
    Q_PROPERTY(double bubbleRounding READ bubbleRounding WRITE setBubbleRounding NOTIFY bubblesChanged)
    // scattered bubbles: each tilted by up to this many degrees either way (0: level)
    Q_PROPERTY(int bubbleTilt READ bubbleTilt WRITE setBubbleTilt NOTIFY bubblesChanged)
    // animated stickers and emoji play in the chat (off: their still picture)
    Q_PROPERTY(bool animatedStickers READ animatedStickers WRITE setAnimatedStickers NOTIFY animatedStickersChanged)
    Q_PROPERTY(bool emojiHints READ emojiHints WRITE setEmojiHints NOTIFY typingChanged)
    // my own picture beside my bubbles, on every network (a copy in the app's
    // data folder; "" for the account's own picture)
    Q_PROPERTY(QString selfAvatar READ selfAvatar NOTIFY selfAvatarChanged)

public:
    explicit Settings(QObject *parent = nullptr);
    ~Settings() override;
    // the QML engine's one; null before the QML asks for it
    static Settings *instance() { return s_instance; }

    // what a skin sets (Skins): bubbles and background, as {property: value}
    QVariantMap look() const;
    void setLook(const QVariantMap &look);
    // while on, changes stay out of the file (a skin being tried on)
    void holdSaving(bool on);

    QString currentService() const { return m_currentService; }
    void setCurrentService(const QString &s);
    QString background() const { return m_background; }
    void setBackground(const QString &id);
    QString customBackground() const { return m_customBackground; }
    void setCustomBackground(const QString &path);
    QUrl backgroundSource() const;
    bool backgroundTiled() const { return m_background != QLatin1String("custom") || m_customTiled; }
    bool customTiled() const { return m_customTiled; }
    int tileDecodeWidth() const;
    int tileLogicalWidth() const;
    void setCustomTiled(bool t);
    QVariantMap serviceBackgrounds() const { return m_serviceBackgrounds; }
    // what a network's chats show ("": the common one): the four values
    // above, with own (it is its own), source, tileLogicalWidth and
    // tileDecodeWidth. For a binding: pass serviceBackgrounds as `watch`, so
    // that it is asked again when any background changes (a property only
    // mentioned, not used, is compiled away)
    Q_INVOKABLE QVariantMap backgroundFor(const QString &service, const QVariantMap &watch = {}) const;
    // one value of a network's own background ("": the common one). The
    // first makes it its own, the rest as they were
    Q_INVOKABLE void setBackgroundFor(const QString &service, const QString &key, const QVariant &value);
    // back to the common one
    Q_INVOKABLE void clearBackgroundFor(const QString &service);
    double backgroundOpacity() const { return m_backgroundOpacity; }
    void setBackgroundOpacity(double o);

    double fontScale() const { return m_fontScale; }
    void setFontScale(double s);
    int chatPixelSize() const;
    static double basePointSize();
    int chatSmallPixelSize() const;
    int chatJumboPixelSize() const;
    // the app's own emoji (emojifont.h) or the system's
    bool ownEmoji() const { return m_ownEmoji; }
    void setOwnEmoji(bool on);
    bool ownEmojiAvailable() const;
    // the font for one emoji, and HTML text with its families as the system
    // draws them. For a binding: pass ownEmoji as `watch`
    Q_INVOKABLE QString emojiFamily(const QString &emoji, bool watch) const;
    Q_INVOKABLE QString emojiHtml(const QString &html, bool watch) const;
    double listFontScale() const { return m_listFontScale; }
    void setListFontScale(double s);
    int listPixelSize() const;
    int listSmallPixelSize() const;
    double headerIconScale() const { return m_headerIconScale; }
    void setHeaderIconScale(double s);

    double uiScale() const { return m_uiScale; }
    void setUiScale(double s);

    QColor ownBubble() const { return m_ownBubble; }
    void setOwnBubble(const QColor &c);
    QColor otherBubble() const { return m_otherBubble; }
    void setOtherBubble(const QColor &c);

    bool spellcheck() const { return m_spellcheck; }
    int cacheLimitMb() const { return m_cacheLimitMb; }
    void setCacheLimitMb(int mb);
    void setSpellcheck(bool on);
    bool spellAutoLanguage() const { return m_spellAutoLanguage; }
    void setSpellAutoLanguage(bool on);
    bool autostart() const;
    void setAutostart(bool on);
    QString autostartError() const { return m_autostartError; }
    bool emojiHints() const { return m_emojiHints; }
    bool animations() const { return m_animations; }
    void setAnimations(bool on);
    double animationSpeed() const { return m_animationSpeed; }
    void setAnimationSpeed(double s);
    double dustSpeed() const { return m_dustSpeed; }
    void setDustSpeed(double s);
    bool notificationsToLinked() const { return m_notificationsToLinked; }
    void setNotificationsToLinked(bool on);
    bool linksExplained() const { return m_linksExplained; }
    void setBackgroundExplained(bool on);
    void setSaveToGallery(bool on);
    void setLinksExplained(bool on);
    int linkLock() const { return m_linkLock; }
    void setLinkLock(int lock);
    bool linkTellPassword() const { return m_linkTellPassword; }
    int linkLevel() const { return m_linkLevel; }
    void setLinkLevel(int level);
    bool linkReuse() const { return m_linkReuse; }
    void setLinkReuse(bool on);
    void setLinkTellPassword(bool on);
    bool hideDeleted() const { return m_hideDeleted; }
    void setHideDeleted(bool on);
    bool groupMedia() const { return m_groupMedia; }
    void setGroupMedia(bool on);
    int mediaQuality() const { return m_mediaQuality; }
    void setMediaQuality(int quality);
    int linkPreviews() const { return m_linkPreviews; }
    void setLinkPreviews(int mode);
    QStringList linkPreviewSites() const { return m_linkPreviewSites; }
    // a site from what was typed (a host or a whole address); false if it isn't one
    Q_INVOKABLE bool addLinkPreviewSite(const QString &typed);
    Q_INVOKABLE void removeLinkPreviewSite(const QString &site);
    int bubbleStyle() const { return m_bubbleStyle; }
    void setBubbleStyle(int style);
    double bubbleRounding() const { return m_bubbleRounding; }
    void setBubbleRounding(double r);
    int bubbleTilt() const { return m_bubbleTilt; }
    bool animatedStickers() const { return m_animatedStickers; }
    void setAnimatedStickers(bool on);
    QString selfAvatar() const { return m_selfAvatar; }
    // takes a picture as mine: cut to a square in the middle and scaled down;
    // false if it can't be read
    Q_INVOKABLE bool setSelfAvatarFrom(const QString &path);
    Q_INVOKABLE void clearSelfAvatar();
    void setBubbleTilt(int degrees);
    // the tilt of one bubble of width x height: a way and an angle from its id
    // (so it stays the same), at most bubbleTilt, and less for a wide bubble,
    // whose corners would otherwise reach far up and down
    Q_INVOKABLE double tiltFor(const QString &id, double width, double height) const;
    // the room a bubble tilted by degrees needs above and below it (each),
    // so it doesn't run into its neighbours
    Q_INVOKABLE static double tiltRoom(double degrees, double width, double height);
    int bubbleAvatars() const { return m_bubbleAvatars; }
    void setBubbleAvatars(int mode);
    void setEmojiHints(bool on);

    // [{id, name, source}] for the picker, "none" first
    Q_INVOKABLE QVariantList backgrounds() const;
    // [{name, color}] ready-made bubble colours
    Q_INVOKABLE QVariantList bubblePresets() const;
    // black or white, whichever reads better on `bg`
    Q_INVOKABLE QColor textOn(const QColor &bg) const;
    // a softer variant of that for times and ticks
    Q_INVOKABLE QColor dimTextOn(const QColor &bg) const;
    // a link colour that stays readable on `bg`
    Q_INVOKABLE QColor linkOn(const QColor &bg, const QColor &themeLink) const;

    // back to the colour scheme's colour for my / others' bubbles
    Q_INVOKABLE void useThemeBubble(bool own);
    // Ctrl+wheel anywhere in the window zooms (taken before any list or
    // scroll view under the pointer can scroll with it)
    Q_INVOKABLE void attachZoom(QWindow *window);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomReset();

Q_SIGNALS:
    void cacheLimitChanged();
    void currentServiceChanged();
    void backgroundChanged();
    void fontScaleChanged();
    void listFontScaleChanged();
    void headerIconScaleChanged();
    void ownEmojiChanged();
    void uiScaleChanged();
    void bubblesChanged();
    void mediaQualityChanged();
    void dustSpeedChanged();
    void animationsChanged();
    void hideDeletedChanged();
    void backgroundExplainedChanged();
    void saveToGalleryChanged();
    void linksChanged();
    void notificationsToLinkedChanged();
    void groupMediaChanged();
    void linkPreviewsChanged();
    void animatedStickersChanged();
    void selfAvatarChanged();
    void typingChanged();
    void autostartChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void scheduleSave();
    void save() const;

    QString m_background = QStringLiteral("none");
    QString m_currentService = QStringLiteral("whatsapp");
    QString m_customBackground;
    double m_backgroundOpacity = 1.0;
    bool m_customTiled = true;
    QVariantMap m_serviceBackgrounds;
    bool m_holdSaving = false;
    bool m_unsaved = false;
    double m_fontScale = 1.0;
    double m_listFontScale = 1.0;
    double m_headerIconScale = 1.0;
    bool m_ownEmoji = false;
    double m_uiScale = 1.0;
    QColor m_ownBubble;
    QColor m_otherBubble;
    bool m_spellcheck = true;
    int m_cacheLimitMb = 0;
    bool m_spellAutoLanguage = false;
    // inside Flatpak: what the portal was last asked (nothing to read back)
    bool m_autostartAsked = false;
    QString m_autostartError;
    bool m_emojiHints = true;
    int m_mediaQuality = 0;
    double m_dustSpeed = 1.0;
    bool m_animations = true;
    double m_animationSpeed = 1.0;
    bool m_hideDeleted = false;
    bool m_linksExplained = false;
    bool m_backgroundExplained = false;
    bool m_saveToGallery = true;
    double m_galleryFrom = 0;
    int m_linkLock = 0;
    bool m_linkTellPassword = true;
    int m_linkLevel = 0;
    bool m_linkReuse = true;
    bool m_notificationsToLinked = true;
    bool m_groupMedia = true;
    int m_linkPreviews = 1;
    QStringList m_linkPreviewSites;
    int m_bubbleStyle = 0;
    int m_bubbleTilt = 0;
    double m_bubbleRounding = 1.25;
    bool m_animatedStickers = true;
    QString m_selfAvatar;
    int m_bubbleAvatars = 0;
    int m_basePixelSize = 0;
    void updateBasePixelSize();
    int m_wheelAccumulated = 0;
    QTimer m_saveTimer;
    static Settings *s_instance;
};
