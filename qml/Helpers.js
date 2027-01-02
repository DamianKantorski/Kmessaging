.pragma library

// the other side's bubble: the theme's second background, or where that is as
// good as the first (Android's light one) a shade off it that can be seen
function bubbleOn(background, second, text) {
    var far = Math.max(Math.abs(background.r - second.r), Math.abs(background.g - second.g), Math.abs(background.b - second.b));
    return far >= 0.03 ? second : Qt.tint(background, Qt.rgba(text.r, text.g, text.b, 0.08));
}

// WhatsApp-style markup to Qt StyledText: escape, linkify, *bold* _italic_
// ~strike~ ```mono``` / `mono`.
function escapeHtml(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}

function richText(s, linkColor) {
    if (!s)
        return "";
    var t = escapeHtml(s);
    // links first, so markup inside a url stays a url
    var links = [];
    t = t.replace(/\b((?:https?:\/\/|www\.)[^\s<]+[^\s<.,:;"')\]!?])/g, function (m) {
        var href = m.indexOf("www.") === 0 ? "http://" + m : m;
        links.push('<a href="' + href + '" style="color:' + linkColor + '">' + m + '</a>');
        return "\u0001" + (links.length - 1) + "\u0002";
    });
    t = t.replace(/```([\s\S]+?)```/g, "<tt>$1</tt>");
    t = t.replace(/`([^`\n]+)`/g, "<tt>$1</tt>");
    t = t.replace(/(^|[\s(])\*([^*\n]+)\*(?=$|[\s.,!?:;)])/g, "$1<b>$2</b>");
    t = t.replace(/(^|[\s(])_([^_\n]+)_(?=$|[\s.,!?:;)])/g, "$1<i>$2</i>");
    t = t.replace(/(^|[\s(])~([^~\n]+)~(?=$|[\s.,!?:;)])/g, "$1<s>$2</s>");
    t = t.replace(/\u0001(\d+)\u0002/g, function (m, i) { return links[parseInt(i)]; });
    return t.replace(/\n/g, "<br>");
}

// Telegram's formatted text (made in C++ from its entities), with its
// spoilers hidden behind a clickable bar unless revealed (their numbers)
function styledText(html, revealed, dimColor) {
    return html.replace(/\u0005(\d+)\u0006([\s\S]*?)\u0007/g, function (m, n, inner) {
        if (revealed.indexOf(parseInt(n)) >= 0)
            return inner;
        var len = inner.replace(/<[^>]*>/g, "").length;
        return '<a href="spoiler:' + n + '"><font color="' + dimColor + '">'
                + "\u2592".repeat(Math.max(3, Math.min(len, 24))) + "</font></a>";
    });
}

// only emoji, at most three: drawn big without a bubble background
function statusText(status) {
    switch (status) {
    case "MESSAGE_STATUS_PENDING": return "🕓";
    case "MESSAGE_STATUS_SENT": return "✓";
    case "MESSAGE_STATUS_DELIVERED": return "✓✓";
    case "MESSAGE_STATUS_READ":
    case "MESSAGE_STATUS_PLAYED": return "✓✓";
    case "MESSAGE_STATUS_FAILED": return "⚠";
    }
    return "";
}

function isRead(status) {
    return status === "MESSAGE_STATUS_READ" || status === "MESSAGE_STATUS_PLAYED";
}

// the file of a picture or a film to keep in a phone's gallery, "" for none:
// one that came, from that time on, and may be seen again
function forGallery(item, from) {
    const media = mediaOf(item) || {};
    return media.path && (item.body_case === "image" || item.body_case === "video") && !isGifFile(item)
        && !item.from_me && !item.view_once && item.t_ms >= from ? media.path : "";
}

function mediaOf(item) {
    switch (item.body_case) {
    case "image": return item.image.media;
    case "video": return item.video.media;
    case "gif": return item.gif.media;
    case "voice": return item.voice.media;
    case "audio": return item.audio.media;
    case "document": return item.document.media;
    case "video_note": return item.video_note.media;
    case "sticker": return item.sticker.media;
    case "location": return item.location.map;
    }
    return null;
}

function isVisual(kind) {
    return kind === "image" || kind === "video" || kind === "gif" || kind === "video_note" || kind === "sticker";
}

function isVideo(kind) {
    return kind === "video" || kind === "gif" || kind === "video_note";
}

// a GIF that is a real GIF file (Session's), not Telegram's or WhatsApp's
// MP4: drawn as a picture that moves, not played as a video
function isGifFile(message) {
    if (!message || message.body_case !== "gif")
        return false;
    const m = mediaOf(message) || {};
    return m.mime === "image/gif";
}

function canEdit(item, now) {
    if (!item || !item.id)
        return false;
    return !!item.from_me && !item.revoked && item.edit_until_ms > now
        && (item.body_case === "text_body" || item.body_case === "" || isVisual(item.body_case));
}

// a stable color per person for sender names in groups
var senderColors = ["#e74c3c", "#e67e22", "#16a085", "#2980b9", "#8e44ad", "#c0392b", "#27ae60", "#d35400", "#1abc9c", "#9b59b6"];
function colorFor(id) {
    var h = 0;
    for (var i = 0; i < id.length; ++i)
        h = (h * 31 + id.charCodeAt(i)) | 0;
    return senderColors[Math.abs(h) % senderColors.length];
}

function typingLine(row, isGroup) {
    if (!row || !row.typists || !row.typists.length)
        return "";
    var recording = row.typists.some(function (t) { return t.recording; });
    if (!isGroup)
        return recording ? qsTr("recording audio…") : qsTr("typing…");
    var names = row.typists.map(function (t) { return t.person.name || t.person.phone; });
    if (names.length === 1)
        return recording ? qsTr("%1 is recording audio…").arg(names[0]) : qsTr("%1 is typing…").arg(names[0]);
    var who = names.length > 2 ? qsTr("%1, %2 and others").arg(names[0]).arg(names[1])
                               : qsTr("%1 and %2").arg(names[0]).arg(names[1]);
    return recording ? qsTr("%1 are recording audio…").arg(who) : qsTr("%1 are typing…").arg(who);
}

// the newest row of a newest-first messages view that the daemon has stored:
// our own still pending one is not stored until WhatsApp's server acks it,
// and chat_mark_read refuses it ("no message ...")
function newestStored(view) {
    for (var i = 0; i < view.count; ++i) {
        var m = view.get(i);
        if (m.id && !(m.from_me && m.status === "MESSAGE_STATUS_PENDING"))
            return m;
    }
    return null;
}

var quickReactions = ["👍", "❤️", "😂", "😮", "😢", "🙏"];

// the messages a row stands for: an album folded from several messages
// (MessageGroups) is all of them, what deleting it deletes
function idsOf(message) {
    return message && message.album_ids && message.album_ids.length ? message.album_ids : [message.id];
}

// the files a row shows: an album's items each, else the row's own
function mediaIdsOf(message) {
    if (message && message.body_case === "album" && message.album)
        return message.album.items.map(m => m.id);
    return [message.id];
}
