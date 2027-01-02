package mx

import (
	"context"
	"encoding/json"
	"fmt"
	"strings"

	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"

	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

type relation struct {
	RelatesTo *struct {
		RelType   string `json:"rel_type"`
		EventID   string `json:"event_id"`
		Key       string `json:"key"`
		InReplyTo *struct {
			EventID string `json:"event_id"`
		} `json:"m.in_reply_to"`
	} `json:"m.relates_to"`
	NewContent json.RawMessage `json:"m.new_content"`
}

// storeEvent keeps an event the bridge sent into a room and tells the app.
// Edits land on their original, reactions and redactions change their target.
//
// album: the network message the event is a part of (bridgev2's message ID,
// for an event that is one of several parts) and its place there, noted in
// the stored content as "km.album" and "km.album_part" so the app can show
// the parts as one album, in order.
func (c *Connector) storeEvent(ctx context.Context, evtID id.EventID, roomID id.RoomID, sender id.UserID, evtType event.Type, content *event.Content, ts int64, live bool, album albumPart) error {
	if evtType == event.EventRedaction {
		redacts := ""
		if red, ok := content.Parsed.(*event.RedactionEventContent); ok {
			redacts = string(red.Redacts)
		}
		if redacts == "" {
			var r struct {
				Redacts string `json:"redacts"`
			}
			raw, _ := json.Marshal(content)
			_ = json.Unmarshal(raw, &r)
			redacts = r.Redacts
		}
		if redacts != "" {
			c.redact(ctx, id.EventID(redacts))
		}
		return nil
	}
	raw, err := json.Marshal(content)
	if err != nil {
		return err
	}
	if evtType == event.EventMessage || evtType == event.EventSticker {
		raw = unwrapForwarded(raw)
	}
	if evtType == event.EventMessage {
		raw = withAlbum(raw, album)
	}
	var rel relation
	_ = json.Unmarshal(raw, &rel)
	e := &store.Event{ID: string(evtID), RoomID: string(roomID), Sender: string(sender), TS: ts,
		Type: evtType.Type, Content: raw}
	if rel.RelatesTo != nil {
		e.RelType = rel.RelatesTo.RelType
		e.Relates = rel.RelatesTo.EventID
	}
	added, err := c.Store.AddEvent(ctx, e, string(c.MeMXID()))
	if err != nil || !added {
		return err
	}
	switch {
	case evtType == event.EventReaction && e.Relates != "":
		c.notifyEvent(ctx, e.Relates)
	case e.RelType == "m.replace" && e.Relates != "" && len(rel.NewContent) > 0:
		if err = c.Store.SetEdited(ctx, e.Relates, rel.NewContent); err != nil {
			return err
		}
		c.notifyEvent(ctx, e.Relates)
	case evtType == event.EventMessage || evtType == event.EventSticker:
		if live {
			c.notifyEvent(ctx, e.ID)
		}
		c.notifyRoom(ctx, string(roomID))
	}
	return nil
}

// unwrapForwarded: a forwarded message comes inside another one (MSC4553)
// that says "Forwarded message" to clients that don't know it, a photo too;
// the store keeps the message itself, with the relations and the rest the
// outer one has. In an edit, the new content likewise.
func unwrapForwarded(raw json.RawMessage) json.RawMessage {
	var outer map[string]json.RawMessage
	if json.Unmarshal(raw, &outer) != nil {
		return raw
	}
	changed := false
	if nc, ok := outer["m.new_content"]; ok {
		if inner := unwrapForwarded(nc); string(inner) != string(nc) {
			outer["m.new_content"] = inner
			changed = true
		}
	}
	var fwd struct {
		Content map[string]json.RawMessage `json:"content"`
	}
	if f, ok := outer[forwardedKey]; ok && json.Unmarshal(f, &fwd) == nil && len(fwd.Content) > 0 {
		delete(outer, forwardedKey)
		// what the outer one only repeats or makes up as a fallback
		for _, k := range []string{"msgtype", "body", "format", "formatted_body", "m.mentions",
			"com.beeper.linkpreviews", "m.url_previews"} {
			delete(outer, k)
		}
		for k, v := range fwd.Content {
			outer[k] = v
		}
		outer["km.forwarded"] = json.RawMessage("true")
		changed = true
	}
	if !changed {
		return raw
	}
	out, err := json.Marshal(outer)
	if err != nil {
		return raw
	}
	return out
}

const forwardedKey = "org.matrix.msc4553.forwarded"

// withAlbum: the content with "km.album" and "km.album_part" set (a message
// sent whole leaves it as it is)
func withAlbum(raw json.RawMessage, album albumPart) json.RawMessage {
	if album.ID == "" {
		return raw
	}
	var fields map[string]json.RawMessage
	if json.Unmarshal(raw, &fields) != nil || fields == nil {
		return raw
	}
	fields["km.album"], _ = json.Marshal(album.ID)
	fields["km.album_part"], _ = json.Marshal(album.Index)
	out, err := json.Marshal(fields)
	if err != nil {
		return raw
	}
	return out
}

func (c *Connector) redact(ctx context.Context, target id.EventID) {
	e, err := c.Store.SetRedacted(ctx, string(target), string(c.MeMXID()))
	if err != nil || e == nil {
		return
	}
	if e.Type == "m.reaction" && e.Relates != "" {
		c.notifyEvent(ctx, e.Relates)
		return
	}
	c.notifyEvent(ctx, e.ID)
	c.notifyRoom(ctx, e.RoomID)
}

// applyState: the room state the app shows (name, topic, picture, members)
func (c *Connector) applyState(ctx context.Context, roomID string, evtType event.Type, stateKey string, content *event.Content) {
	raw, err := json.Marshal(content)
	if err != nil {
		return
	}
	switch evtType {
	case event.StateRoomName:
		var v event.RoomNameEventContent
		_ = json.Unmarshal(raw, &v)
		_ = c.Store.SetRoomField(ctx, roomID, "name", v.Name)
	case event.StateTopic:
		var v event.TopicEventContent
		_ = json.Unmarshal(raw, &v)
		_ = c.Store.SetRoomField(ctx, roomID, "topic", v.Topic)
	case event.StateRoomAvatar:
		var v event.RoomAvatarEventContent
		_ = json.Unmarshal(raw, &v)
		_ = c.Store.SetRoomField(ctx, roomID, "avatar", string(v.URL))
	case event.StateBridge:
		// (the connectors say here that someone was blocked, on whichever device)
		var v event.BridgeEventContent
		_ = json.Unmarshal(raw, &v)
		_ = c.Store.SetRoomField(ctx, roomID, "blocked", b2i(v.Channel.UserBlocked))
	case event.StateMember:
		var v event.MemberEventContent
		_ = json.Unmarshal(raw, &v)
		if v.Membership == "" {
			v.Membership = event.MembershipJoin
		}
		_ = c.Store.SetMember(ctx, roomID, &store.Member{UserID: stateKey, Membership: string(v.Membership),
			Name: v.Displayname, Avatar: string(v.AvatarURL)})
	}
}

// ---- rows for the app ----

// LastRow: a room's last message, as the chat list shows it
type LastRow struct {
	Preview     string `json:"preview,omitempty"`
	PreviewFrom string `json:"preview_from,omitempty"`
	PreviewMine bool   `json:"preview_mine,omitempty"`
	// of my last message: "sending", "sent", "failed"
	PreviewStatus string `json:"preview_status,omitempty"`
}

// KeptRow: the last one that has not been deleted
type KeptRow struct {
	LastRow
	TS int64 `json:"ts"`
}

type RoomRow struct {
	*store.Room
	LastRow
	// only when the last one has been: the app may hide those
	Kept       *KeptRow `json:"kept,omitempty"`
	Members    int      `json:"members"`
	DMAvatar   string   `json:"dm_avatar,omitempty"`
	AvatarPath string   `json:"avatar_path,omitempty"`
}

// LocalPath: the file of an mxc:// URI in the media store ("" if unknown)
func (c *Connector) LocalPath(ctx context.Context, uri string) string { return c.localPath(ctx, uri) }

// localPath: the file of an mxc:// URI in the media store ("" if unknown)
func (c *Connector) localPath(ctx context.Context, uri string) string {
	if uri == "" {
		return ""
	}
	if m, _ := c.Store.Media(ctx, uri); m != nil {
		return m.Path
	}
	return ""
}

func (c *Connector) lastRow(ctx context.Context, r *store.Room, last *store.Event) LastRow {
	row := LastRow{Preview: previewOf(last), PreviewMine: last.Sender == string(c.MeMXID())}
	if row.PreviewMine {
		row.PreviewStatus = last.Status
	} else if !r.IsDM {
		row.PreviewFrom = c.displayName(ctx, r.ID, last.Sender)
	}
	return row
}

func (c *Connector) RoomRow(ctx context.Context, r *store.Room) *RoomRow {
	row := &RoomRow{Room: r}
	members, _ := c.Store.Members(ctx, r.ID)
	me, bot := string(c.MeMXID()), "@bridgebot:"+c.Server
	others := 0
	var names []string
	for _, m := range members {
		if m.UserID != me && m.UserID != bot && m.Membership == "join" {
			others++
			if m.Name != "" {
				names = append(names, firstName(m.Name))
			}
			if r.IsDM && r.DMUser == "" {
				r.DMUser = m.UserID
			}
		}
	}
	row.Members = others
	if !r.IsDM && r.Name == "" && len(names) > 0 {
		// an unnamed group is called after its members, as Messenger does
		r.Name = groupName(names, others)
	}
	if r.IsDM && r.DMUser != "" {
		name, avatar := c.Store.Profile(ctx, r.DMUser)
		if r.Name == "" {
			r.Name = name
		}
		row.DMAvatar = avatar
		if r.Avatar == "" {
			r.Avatar = avatar
		}
	}
	if last, _ := c.Store.LastMessage(ctx, r.ID); last != nil {
		row.LastRow = c.lastRow(ctx, r, last)
		if last.Redacted {
			if kept, _ := c.Store.LastKept(ctx, r.ID); kept != nil {
				row.Kept = &KeptRow{LastRow: c.lastRow(ctx, r, kept), TS: kept.TS}
			} else {
				row.Kept = &KeptRow{}
			}
		}
		if last.TS > r.LastTS {
			r.LastTS = last.TS
		}
	}
	row.AvatarPath = c.localPath(ctx, r.Avatar)
	return row
}

func firstName(name string) string {
	if i := strings.IndexByte(name, ' '); i > 0 {
		return name[:i]
	}
	return name
}

// groupName: "Anna, Marek, Ola" or "Anna, Marek, Ola +4"
func groupName(names []string, total int) string {
	const shown = 3
	if len(names) > shown {
		names = names[:shown]
	}
	out := strings.Join(names, ", ")
	if rest := total - len(names); rest > 0 {
		out += fmt.Sprintf(" +%d", rest)
	}
	return out
}

func previewOf(e *store.Event) string {
	if e.Redacted {
		return "🚫"
	}
	content := e.Content
	if len(e.Edited) > 0 {
		content = e.Edited
	}
	var m struct {
		MsgType string `json:"msgtype"`
		Body    string `json:"body"`
	}
	_ = json.Unmarshal(content, &m)
	if kind := unsupportedKind(content); kind != "" {
		return "unsupported:" + kind
	}
	var action struct {
		Action *event.BeeperActionMessage `json:"com.beeper.action_message"`
	}
	if json.Unmarshal(content, &action) == nil && action.Action != nil && action.Action.Type == event.BeeperActionMessageCall {
		return "call:" + string(action.Action.CallType)
	}
	body := m.Body
	if i := strings.IndexByte(body, '\n'); i >= 0 {
		body = body[:i]
	}
	switch {
	case e.Type == "m.sticker":
		return "sticker:" + body
	case m.MsgType == "m.image", m.MsgType == "m.video", m.MsgType == "m.audio", m.MsgType == "m.file", m.MsgType == "m.location":
		return m.MsgType + ":" + body
	}
	return body
}

// unsupportedKind: what the connector couldn't show ("" for a message it
// could). mautrix-meta replaces such a message with a notice in English:
// "xma" for an attachment of the encrypted chats without text (call logs,
// payments, shares; the type isn't kept), "gone" for a file Signal's phone no
// longer had when it handed over its history, "other" for the rest.
func unsupportedKind(content json.RawMessage) string {
	var m struct {
		MsgType     string `json:"msgtype"`
		Body        string `json:"body"`
		Unsupported bool   `json:"fi.mau.unsupported"`
		MetaType    string `json:"fi.mau.meta.temporary_unsupported_type"`
	}
	if json.Unmarshal(content, &m) != nil || m.MsgType != "m.notice" {
		return ""
	}
	switch {
	case m.MetaType == "Armadillo ExtendedContentMessage" && strings.HasPrefix(m.Body, "Unsupported message"):
		return "xma"
	case strings.HasPrefix(m.Body, "Attachment no longer available"):
		return "gone"
	case m.Unsupported, strings.HasPrefix(m.Body, "Unsupported message"), strings.HasPrefix(m.Body, "Unsupported encrypted"),
		// mautrix-signal's
		m.Body == "The bridge does not support this message type yet.",
		m.Body == "Payments are not yet supported",
		m.Body == "Gift badges are not yet supported",
		m.Body == "Downloading attachments from backup is not yet supported",
		strings.HasPrefix(m.Body, "Failed to handle attachment"):
		return "other"
	}
	return ""
}

func (c *Connector) displayName(ctx context.Context, roomID, userID string) string {
	if m, _ := c.Store.Member(ctx, roomID, userID); m != nil && m.Name != "" {
		return m.Name
	}
	if name, _ := c.Store.Profile(ctx, userID); name != "" {
		return name
	}
	return userID
}

type ReplyRow struct {
	ID         string `json:"id"`
	Sender     string `json:"sender"`
	SenderName string `json:"sender_name"`
	FromMe     bool   `json:"from_me"`
	Preview    string `json:"preview"`
	// a picture of it, or the film one can be taken from; of a text with a
	// link all of it (the preview is one line) and its card's title
	ThumbPath string `json:"thumb_path,omitempty"`
	VideoPath string `json:"video_path,omitempty"`
	Video     bool   `json:"video,omitempty"`
	Text      string `json:"text,omitempty"`
	LinkTitle string `json:"link_title,omitempty"`
}

type EventRow struct {
	*store.Event
	SenderName       string            `json:"sender_name"`
	SenderAvatar     string            `json:"sender_avatar,omitempty"`
	FromMe           bool              `json:"from_me"`
	Reactions        []*store.Reaction `json:"reactions,omitempty"`
	ReplyTo          *ReplyRow         `json:"reply_to,omitempty"`
	ReadByAll        bool              `json:"read,omitempty"`
	SenderAvatarPath string            `json:"sender_avatar_path,omitempty"`
	MediaPath        string            `json:"media_path,omitempty"`
	Starred          bool              `json:"starred,omitempty"`
	// what the connector couldn't show: "xma", "gone" or "other" (unsupportedKind)
	Unsupported string          `json:"unsupported,omitempty"`
	ThumbPath   string          `json:"thumb_path,omitempty"`
	LinkPreview *LinkPreviewRow `json:"link_preview,omitempty"`
}

// LinkPreviewRow: the card the network sent for a link (com.beeper.linkpreviews)
type LinkPreviewRow struct {
	URL         string `json:"url"`
	Title       string `json:"title"`
	Description string `json:"description,omitempty"`
	SiteName    string `json:"site_name,omitempty"`
	ImagePath   string `json:"image_path,omitempty"`
	Width       int    `json:"width,omitempty"`
	Height      int    `json:"height,omitempty"`
}

// linkCard: the card that came with a message's link (nil: none)
func (c *Connector) linkCard(ctx context.Context, content json.RawMessage) *LinkPreviewRow {
	var previews struct {
		List []*event.BeeperLinkPreview `json:"com.beeper.linkpreviews"`
	}
	_ = json.Unmarshal(content, &previews)
	for _, p := range previews.List {
		if p == nil || p.Title == "" {
			continue
		}
		url := p.CanonicalURL
		if url == "" {
			url = p.MatchedURL
		}
		return &LinkPreviewRow{URL: url, Title: p.Title, Description: p.Description, SiteName: p.SiteName,
			ImagePath: c.localPath(ctx, string(p.ImageURL)), Width: int(p.ImageWidth), Height: int(p.ImageHeight)}
	}
	return nil
}

// picture: what of a quoted message can be seen in the quote
func (r *ReplyRow) picture(ctx context.Context, c *Connector, t *store.Event) {
	if t.Redacted || unsupportedKind(t.Content) != "" {
		return
	}
	var m struct {
		MsgType string `json:"msgtype"`
		Body    string `json:"body"`
		URL     string `json:"url"`
		Info    struct {
			MimeType     string `json:"mimetype"`
			ThumbnailURL string `json:"thumbnail_url"`
		} `json:"info"`
	}
	_ = json.Unmarshal(t.Content, &m)
	r.ThumbPath = c.localPath(ctx, m.Info.ThumbnailURL)
	switch {
	case t.Type == "m.sticker", m.MsgType == "m.image":
		if m.Info.MimeType == "" || strings.HasPrefix(m.Info.MimeType, "image/") {
			if path := c.localPath(ctx, m.URL); path != "" {
				r.ThumbPath = path
			}
		}
	case m.MsgType == "m.video":
		r.Video = true
		if r.ThumbPath == "" {
			r.VideoPath = c.localPath(ctx, m.URL)
		}
	case m.MsgType == "m.file", m.MsgType == "m.audio":
	default:
		r.ThumbPath = ""
		content := t.Content
		if len(t.Edited) > 0 {
			content = t.Edited
			_ = json.Unmarshal(content, &m)
		}
		if !strings.Contains(strings.ToLower(m.Body), "http") {
			return
		}
		r.Text = m.Body
		if card := c.linkCard(ctx, t.Content); card != nil && strings.Contains(m.Body, card.URL) {
			r.ThumbPath, r.LinkTitle = card.ImagePath, card.Title
		}
	}
}

func (c *Connector) EventRow(ctx context.Context, e *store.Event) *EventRow {
	me := string(c.MeMXID())
	row := &EventRow{Event: e, FromMe: e.Sender == me}
	if m, _ := c.Store.Member(ctx, e.RoomID, e.Sender); m != nil {
		row.SenderName, row.SenderAvatar = m.Name, m.Avatar
	}
	if row.SenderName == "" {
		row.SenderName, row.SenderAvatar = c.Store.Profile(ctx, e.Sender)
	}
	row.SenderAvatarPath = c.localPath(ctx, row.SenderAvatar)
	row.Unsupported = unsupportedKind(e.Content)
	row.Starred = c.Store.Starred(ctx, e.ID)
	var media struct {
		URL  string `json:"url"`
		Info struct {
			ThumbnailURL string `json:"thumbnail_url"`
		} `json:"info"`
	}
	_ = json.Unmarshal(e.Content, &media)
	row.MediaPath = c.localPath(ctx, media.URL)
	row.ThumbPath = c.localPath(ctx, media.Info.ThumbnailURL)
	row.LinkPreview = c.linkCard(ctx, e.Content)
	row.Reactions, _ = c.Store.Reactions(ctx, e.ID, me)
	var rel relation
	_ = json.Unmarshal(e.Content, &rel)
	if rel.RelatesTo != nil && rel.RelatesTo.InReplyTo != nil && rel.RelatesTo.InReplyTo.EventID != "" {
		if t, _ := c.Store.Event(ctx, rel.RelatesTo.InReplyTo.EventID); t != nil {
			row.ReplyTo = &ReplyRow{ID: t.ID, Sender: t.Sender, SenderName: c.displayName(ctx, t.RoomID, t.Sender),
				FromMe: t.Sender == me, Preview: previewOf(t)}
			row.ReplyTo.picture(ctx, c, t)
		} else {
			row.ReplyTo = &ReplyRow{ID: rel.RelatesTo.InReplyTo.EventID}
		}
	}
	if row.FromMe {
		// read when every other member has read past it
		members, _ := c.Store.Members(ctx, e.RoomID)
		bot := "@bridgebot:" + c.Server
		any, all := false, true
		for _, m := range members {
			if m.UserID == me || m.UserID == bot || m.Membership != "join" {
				continue
			}
			any = true
			if m.ReadTS < e.TS {
				all = false
			}
		}
		row.ReadByAll = any && all
	}
	return row
}

func (c *Connector) notifyEvent(ctx context.Context, eventID string) {
	e, err := c.Store.Event(ctx, eventID)
	if err != nil || e == nil {
		return
	}
	// a reaction or an edit shows on the message it belongs to
	if (e.Type == "m.reaction" || e.RelType == "m.replace") && e.Relates != "" {
		if e, err = c.Store.Event(ctx, e.Relates); err != nil || e == nil {
			return
		}
	} else if e.Type != "m.room.message" && e.Type != "m.sticker" {
		return
	}
	c.Notifier.Notify(Update{"update": "event", "network": c.Network, "room": e.RoomID, "event": c.EventRow(ctx, e)})
}

func (c *Connector) notifyRoom(ctx context.Context, roomID string) {
	r, err := c.Store.Room(ctx, roomID)
	if err != nil || r == nil {
		return
	}
	c.Notifier.Notify(Update{"update": "room", "network": c.Network, "room": c.RoomRow(ctx, r)})
}

// NotifyEvent: a message changed outside the bridge (starred)
func (c *Connector) NotifyEvent(ctx context.Context, eventID string) { c.notifyEvent(ctx, eventID) }

// RemoveEvent: a message deleted for me, out of the store and the app's view
func (c *Connector) RemoveEvent(ctx context.Context, eventID string) error {
	e, err := c.Store.DeleteEvent(ctx, eventID, string(c.MeMXID()))
	if err != nil || e == nil {
		return err
	}
	c.Notifier.Notify(Update{"update": "event_removed", "network": c.Network, "room": e.RoomID, "event": eventID})
	c.notifyRoom(ctx, e.RoomID)
	return nil
}
