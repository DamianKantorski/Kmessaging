package mx

import (
	"bytes"
	"context"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"mime"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"maunium.net/go/mautrix"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"

	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

type intentKind int

const (
	kindBot intentKind = iota
	kindUser
	kindGhost
)

// Intent: one Matrix user as the bridge core sees it (the bot, the local
// user's double puppet, or a ghost of a network user)
type Intent struct {
	c    *Connector
	mxid id.UserID
	kind intentKind
}

var _ bridgev2.MatrixAPI = (*Intent)(nil)

func (in *Intent) GetMXID() id.UserID   { return in.mxid }
func (in *Intent) IsDoublePuppet() bool { return in.kind == kindUser }

func newEventID(server string) id.EventID {
	b := make([]byte, 18)
	_, _ = rand.Read(b)
	return id.EventID("$" + base64.RawURLEncoding.EncodeToString(b) + ":" + server)
}

func (in *Intent) SendMessage(ctx context.Context, roomID id.RoomID, eventType event.Type, content *event.Content, extra *bridgev2.MatrixSendExtra) (*mautrix.RespSendEvent, error) {
	ts := time.Now().UnixMilli()
	if extra != nil && !extra.Timestamp.IsZero() {
		ts = extra.Timestamp.UnixMilli()
	}
	evtID := newEventID(in.c.Server)
	if eventType == event.EventRedaction {
		if red, ok := content.Parsed.(*event.RedactionEventContent); ok && red.Redacts != "" {
			in.c.redact(ctx, red.Redacts)
		}
		return &mautrix.RespSendEvent{EventID: evtID}, nil
	}
	if err := in.c.storeEvent(ctx, evtID, roomID, in.mxid, eventType, content, ts, true, albumOf(extra)); err != nil {
		return nil, err
	}
	in.c.markFirstPart(ctx, extra)
	return &mautrix.RespSendEvent{EventID: evtID}, nil
}

func (in *Intent) SendState(ctx context.Context, roomID id.RoomID, eventType event.Type, stateKey string, content *event.Content, ts time.Time) (*mautrix.RespSendEvent, error) {
	in.c.applyState(ctx, string(roomID), eventType, stateKey, content)
	in.c.notifyRoom(ctx, string(roomID))
	return &mautrix.RespSendEvent{EventID: newEventID(in.c.Server)}, nil
}

func (in *Intent) MarkRead(ctx context.Context, roomID id.RoomID, eventID id.EventID, ts time.Time) error {
	at := ts.UnixMilli()
	if e, _ := in.c.Store.Event(ctx, string(eventID)); e != nil && e.TS > at {
		at = e.TS
	}
	if at <= 0 {
		at = time.Now().UnixMilli()
	}
	if in.kind == kindUser {
		if err := in.c.Store.MarkRead(ctx, string(roomID), at, string(in.c.MeMXID())); err != nil {
			return err
		}
		in.c.notifyRoom(ctx, string(roomID))
		return nil
	}
	if err := in.c.Store.SetMemberRead(ctx, string(roomID), string(in.mxid), at); err != nil {
		return err
	}
	in.c.Notifier.Notify(Update{"update": "receipt", "network": in.c.Network, "room": string(roomID),
		"user": string(in.mxid), "ts": at})
	return nil
}

func (in *Intent) MarkUnread(ctx context.Context, roomID id.RoomID, unread bool) error {
	if err := in.c.Store.SetRoomField(ctx, string(roomID), "marked_unread", b2i(unread)); err != nil {
		return err
	}
	in.c.notifyRoom(ctx, string(roomID))
	return nil
}

func (in *Intent) MarkTyping(ctx context.Context, roomID id.RoomID, typingType bridgev2.TypingType, timeout time.Duration) error {
	in.c.Notifier.Notify(Update{"update": "typing", "network": in.c.Network, "room": string(roomID),
		"user": string(in.mxid), "typing": timeout > 0, "timeout_ms": timeout.Milliseconds()})
	return nil
}

// ---- media: files under MediaDir, named by their hash ----

func (c *Connector) mediaURI(hash string) id.ContentURIString {
	return id.ContentURIString("mxc://" + c.Server + "/" + hash)
}

// extFor: the ending a file is kept under. The name is the network's: of it
// only letters and digits (a colon is something else on Windows, and a zero
// byte no file can have)
func extFor(fileName, mimeType string) string {
	ext := strings.ToLower(filepath.Ext(fileName))
	plain := strings.TrimLeft(ext, ".") != "" && strings.IndexFunc(ext[min(1, len(ext)):], func(r rune) bool {
		return (r < 'a' || r > 'z') && (r < '0' || r > '9')
	}) < 0
	if plain && len(ext) <= 6 {
		return ext
	}
	if exts, _ := mime.ExtensionsByType(mimeType); len(exts) > 0 {
		return exts[0]
	}
	return ""
}

func (c *Connector) saveMedia(ctx context.Context, src io.Reader, fileName, mimeType string) (id.ContentURIString, error) {
	if err := os.MkdirAll(c.MediaDir, 0o700); err != nil {
		return "", err
	}
	tmp, err := os.CreateTemp(c.MediaDir, ".upload-*")
	if err != nil {
		return "", err
	}
	defer os.Remove(tmp.Name())
	h := sha256.New()
	size, err := io.Copy(io.MultiWriter(tmp, h), src)
	if cerr := tmp.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return "", err
	}
	hash := hex.EncodeToString(h.Sum(nil))[:40]
	path := filepath.Join(c.MediaDir, hash+extFor(fileName, mimeType))
	if err = os.Rename(tmp.Name(), path); err != nil {
		return "", err
	}
	uri := c.mediaURI(hash)
	err = c.Store.PutMedia(ctx, &store.Media{URI: string(uri), Path: path, Name: fileName, Mime: mimeType, Size: size})
	return uri, err
}

// SaveLocalFile: a file the app wants to send, copied into the media store
func (c *Connector) SaveLocalFile(ctx context.Context, path, mimeType string) (id.ContentURIString, int64, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", 0, err
	}
	defer f.Close()
	st, _ := f.Stat()
	uri, err := c.saveMedia(ctx, f, filepath.Base(path), mimeType)
	var size int64
	if st != nil {
		size = st.Size()
	}
	return uri, size, err
}

func (c *Connector) MediaPath(ctx context.Context, uri string) (string, error) {
	m, err := c.Store.Media(ctx, uri)
	if err != nil {
		return "", err
	} else if m == nil {
		return "", fmt.Errorf("unknown media %s", uri)
	}
	return m.Path, nil
}

func (in *Intent) DownloadMedia(ctx context.Context, uri id.ContentURIString, file *event.EncryptedFileInfo) ([]byte, error) {
	if file != nil {
		uri = file.URL
	}
	path, err := in.c.MediaPath(ctx, string(uri))
	if err != nil {
		return nil, err
	}
	return os.ReadFile(path)
}

func (in *Intent) DownloadMediaToFile(ctx context.Context, uri id.ContentURIString, file *event.EncryptedFileInfo, writable bool, callback func(*os.File) error) error {
	if file != nil {
		uri = file.URL
	}
	path, err := in.c.MediaPath(ctx, string(uri))
	if err != nil {
		return err
	}
	if !writable {
		f, err := os.Open(path)
		if err != nil {
			return err
		}
		defer f.Close()
		return callback(f)
	}
	// a private copy the callback may change
	tmp, err := os.CreateTemp("", "kmb-media-*")
	if err != nil {
		return err
	}
	defer os.Remove(tmp.Name())
	defer tmp.Close()
	src, err := os.Open(path)
	if err != nil {
		return err
	}
	_, err = io.Copy(tmp, src)
	src.Close()
	if err != nil {
		return err
	}
	if _, err = tmp.Seek(0, io.SeekStart); err != nil {
		return err
	}
	return callback(tmp)
}

func (in *Intent) UploadMedia(ctx context.Context, roomID id.RoomID, data []byte, fileName, mimeType string) (id.ContentURIString, *event.EncryptedFileInfo, error) {
	uri, err := in.c.saveMedia(ctx, bytes.NewReader(data), fileName, mimeType)
	return uri, nil, err
}

func (in *Intent) UploadMediaStream(ctx context.Context, roomID id.RoomID, size int64, requireFile bool, cb bridgev2.FileStreamCallback) (id.ContentURIString, *event.EncryptedFileInfo, error) {
	tmp, err := os.CreateTemp("", "kmb-upload-*")
	if err != nil {
		return "", nil, err
	}
	defer os.Remove(tmp.Name())
	res, err := cb(tmp)
	if err != nil {
		tmp.Close()
		return "", nil, err
	}
	src := tmp.Name()
	if res.ReplacementFile != "" {
		tmp.Close()
		src = res.ReplacementFile
		defer os.Remove(res.ReplacementFile)
	} else if err = tmp.Close(); err != nil {
		return "", nil, err
	}
	f, err := os.Open(src)
	if err != nil {
		return "", nil, err
	}
	defer f.Close()
	uri, err := in.c.saveMedia(ctx, f, res.FileName, res.MimeType)
	return uri, nil, err
}

// ---- profiles ----

func (in *Intent) SetDisplayName(ctx context.Context, name string) error {
	err := in.c.Store.SetProfile(ctx, string(in.mxid), &name, nil)
	in.c.Notifier.Notify(Update{"update": "profile", "network": in.c.Network, "user": string(in.mxid), "name": name})
	return err
}

func (in *Intent) SetAvatarURL(ctx context.Context, avatarURL id.ContentURIString) error {
	a := string(avatarURL)
	err := in.c.Store.SetProfile(ctx, string(in.mxid), nil, &a)
	in.c.Notifier.Notify(Update{"update": "profile", "network": in.c.Network, "user": string(in.mxid), "avatar": a})
	return err
}

func (in *Intent) SetExtraProfileMeta(ctx context.Context, data any) error { return nil }

func (in *Intent) SetProfile(ctx context.Context, data any) error {
	raw, err := json.Marshal(data)
	if err != nil {
		return err
	}
	var p struct {
		Displayname *string `json:"displayname"`
		AvatarURL   *string `json:"avatar_url"`
	}
	_ = json.Unmarshal(raw, &p)
	if p.Displayname != nil {
		_ = in.SetDisplayName(ctx, *p.Displayname)
	}
	if p.AvatarURL != nil {
		_ = in.SetAvatarURL(ctx, id.ContentURIString(*p.AvatarURL))
	}
	return nil
}

// ---- rooms ----

func (in *Intent) CreateRoom(ctx context.Context, req *mautrix.ReqCreateRoom) (id.RoomID, error) {
	roomID := req.BeeperLocalRoomID
	if roomID == "" {
		roomID = req.MeowRoomID
	}
	if roomID == "" {
		b := make([]byte, 12)
		_, _ = rand.Read(b)
		roomID = id.RoomID("!" + base64.RawURLEncoding.EncodeToString(b) + ":" + in.c.Server)
	}
	// the chat list's time is its newest message's; a new empty room sorts last
	r := &store.Room{ID: string(roomID), Name: req.Name, Topic: req.Topic, IsDM: req.IsDirect}
	if req.MeowCreateTS > 0 {
		r.LastTS = req.MeowCreateTS
	}
	if err := in.c.Store.CreateRoom(ctx, r); err != nil {
		return "", err
	}
	_ = in.c.Store.SetMember(ctx, string(roomID), &store.Member{UserID: string(in.mxid), Membership: "join"})
	for _, evt := range req.InitialState {
		sk := ""
		if evt.StateKey != nil {
			sk = *evt.StateKey
		}
		in.c.applyState(ctx, string(roomID), evt.Type, sk, &evt.Content)
	}
	for _, u := range append(append([]id.UserID{}, req.BeeperInitialMembers...), req.Invite...) {
		_ = in.c.Store.SetMember(ctx, string(roomID), &store.Member{UserID: string(u), Membership: "join"})
	}
	if req.IsDirect {
		for _, u := range req.Invite {
			if _, isGhost := in.c.ParseGhostMXID(u); isGhost {
				_ = in.c.Store.SetRoomField(ctx, string(roomID), "dm_user", string(u))
				break
			}
		}
	}
	in.c.notifyRoom(ctx, string(roomID))
	return roomID, nil
}

func (in *Intent) DeleteRoom(ctx context.Context, roomID id.RoomID, puppetsOnly bool) error {
	if puppetsOnly {
		return nil
	}
	if err := in.c.Store.DeleteRoom(ctx, string(roomID)); err != nil {
		return err
	}
	in.c.Notifier.Notify(Update{"update": "room_deleted", "network": in.c.Network, "room": string(roomID)})
	return nil
}

func (in *Intent) EnsureJoined(ctx context.Context, roomID id.RoomID, params ...bridgev2.EnsureJoinedParams) error {
	if m, _ := in.c.Store.Member(ctx, string(roomID), string(in.mxid)); m != nil && m.Membership == "join" {
		return nil
	}
	return in.c.Store.SetMember(ctx, string(roomID), &store.Member{UserID: string(in.mxid), Membership: "join"})
}

func (in *Intent) EnsureInvited(ctx context.Context, roomID id.RoomID, userID id.UserID) error {
	if m, _ := in.c.Store.Member(ctx, string(roomID), string(userID)); m != nil && m.Membership == "join" {
		return nil
	}
	return in.c.Store.SetMember(ctx, string(roomID), &store.Member{UserID: string(userID), Membership: "join"})
}

func (in *Intent) TagRoom(ctx context.Context, roomID id.RoomID, tag event.RoomTag, isTagged bool) error {
	r, err := in.c.Store.Room(ctx, string(roomID))
	if err != nil || r == nil {
		return err
	}
	tags := map[string]bool{}
	for _, t := range strings.Split(r.Tags, ",") {
		if t != "" {
			tags[t] = true
		}
	}
	if isTagged {
		tags[string(tag)] = true
	} else {
		delete(tags, string(tag))
	}
	var list []string
	for t := range tags {
		list = append(list, t)
	}
	if err = in.c.Store.SetRoomField(ctx, string(roomID), "tags", strings.Join(list, ",")); err != nil {
		return err
	}
	in.c.notifyRoom(ctx, string(roomID))
	return nil
}

func (in *Intent) MuteRoom(ctx context.Context, roomID id.RoomID, until time.Time) error {
	var ms int64
	if !until.IsZero() {
		ms = until.UnixMilli()
	}
	if err := in.c.Store.SetRoomField(ctx, string(roomID), "muted_until", ms); err != nil {
		return err
	}
	in.c.notifyRoom(ctx, string(roomID))
	return nil
}

func (in *Intent) GetEvent(ctx context.Context, roomID id.RoomID, eventID id.EventID) (*event.Event, error) {
	e, err := in.c.Store.Event(ctx, string(eventID))
	if err != nil || e == nil {
		return nil, err
	}
	evt := &event.Event{
		ID: id.EventID(e.ID), RoomID: id.RoomID(e.RoomID), Sender: id.UserID(e.Sender), Timestamp: e.TS,
		Type: event.Type{Type: e.Type, Class: event.MessageEventType},
	}
	evt.Content.VeryRaw = json.RawMessage(e.Content)
	_ = evt.Content.ParseRaw(evt.Type)
	return evt, nil
}

func b2i(b bool) int {
	if b {
		return 1
	}
	return 0
}

// albumPart: the network message an event is one part of, and which part
type albumPart struct {
	ID    string
	Index int
}

// albumOf: the network message an event is a part of, when it is one part
// of several (bridgev2 gives every part of a message the message's ID and a
// part ID of its own); empty for a message sent whole. The part's number is
// the one its ID ends with (mautrix-meta's "2", "attachment_2"), 0 if none.
//
// The first part may have no ID of its own, and looks like a whole message
// until the next one comes: albumsOf and markFirstPart see to it.
func albumOf(extra *bridgev2.MatrixSendExtra) albumPart {
	if extra == nil || extra.MessageMeta == nil || extra.MessageMeta.PartID == "" {
		return albumPart{}
	}
	return albumPart{ID: string(extra.MessageMeta.ID), Index: partNumber(string(extra.MessageMeta.PartID))}
}

func partNumber(part string) int {
	end := len(part)
	for end > 0 && part[end-1] >= '0' && part[end-1] <= '9' {
		end--
	}
	n, _ := strconv.Atoi(part[end:])
	return n
}

// albumsOf: the same for messages that come at once, their first parts too
func albumsOf(extras []*bridgev2.MatrixSendExtra) []albumPart {
	out := make([]albumPart, len(extras))
	several := map[string]bool{}
	for i, extra := range extras {
		out[i] = albumOf(extra)
		if out[i].ID != "" {
			several[out[i].ID] = true
		}
	}
	for i, extra := range extras {
		if out[i].ID == "" && extra != nil && extra.MessageMeta != nil && several[string(extra.MessageMeta.ID)] {
			out[i].ID = string(extra.MessageMeta.ID)
		}
	}
	return out
}

// markFirstPart: a later part of a message has come, so its first one,
// stored as a message of its own, belongs to an album
func (c *Connector) markFirstPart(ctx context.Context, extra *bridgev2.MatrixSendExtra) {
	album := albumOf(extra)
	if album.ID == "" || c.Bridge == nil || c.Bridge.DB == nil {
		return
	}
	m := extra.MessageMeta
	first, err := c.Bridge.DB.Message.GetPartByID(ctx, m.Room.Receiver, m.ID, "")
	if err != nil || first == nil {
		return
	}
	if done, err := c.markAlbum(ctx, string(first.MXID), albumPart{ID: album.ID}); err == nil && done {
		c.notifyEvent(ctx, string(first.MXID))
	}
}

// markAlbum notes on a stored message that it is a part of an album; false
// when it knows already, or is not there
func (c *Connector) markAlbum(ctx context.Context, eventID string, album albumPart) (bool, error) {
	e, err := c.Store.Event(ctx, eventID)
	if err != nil || e == nil || e.Type != event.EventMessage.Type {
		return false, err
	}
	var has struct {
		Album string `json:"km.album"`
	}
	if json.Unmarshal(e.Content, &has) != nil || has.Album != "" {
		return false, nil
	}
	return true, c.Store.SetContent(ctx, eventID, withAlbum(e.Content, album))
}

const albumsMarkedKey = "albums_marked"

// MarkAlbums, once: albums stored before their parts were noted as such, and
// the first part of each, which never was. The bridge's database knows them.
func (c *Connector) MarkAlbums(ctx context.Context) (int, error) {
	if c.Store.Get(ctx, albumsMarkedKey) != "" {
		return 0, nil
	}
	rows, err := c.Bridge.DB.Query(ctx, `SELECT id, part_id, mxid FROM message
		WHERE part_id NOT LIKE 'pollvote:%' AND (room_id, room_receiver, id) IN (
			SELECT room_id, room_receiver, id FROM message WHERE part_id NOT LIKE 'pollvote:%'
			GROUP BY room_id, room_receiver, id HAVING COUNT(*) > 1)`)
	if err != nil {
		return 0, err
	}
	type part struct{ id, part, mxid string }
	var parts []part
	for rows.Next() {
		var p part
		if err = rows.Scan(&p.id, &p.part, &p.mxid); err != nil {
			_ = rows.Close()
			return 0, err
		}
		parts = append(parts, p)
	}
	if err = rows.Err(); err != nil {
		return 0, err
	}
	n := 0
	for _, p := range parts {
		done, err := c.markAlbum(ctx, p.mxid, albumPart{ID: p.id, Index: partNumber(p.part)})
		if err != nil {
			return n, err
		} else if done {
			n++
		}
	}
	return n, c.Store.Set(ctx, albumsMarkedKey, "1")
}
