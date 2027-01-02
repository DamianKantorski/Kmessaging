package mx

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"go.mau.fi/util/ptr"
	"time"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"
)

// What the app does, as the Matrix events a client would send. Each one is
// stored first, as a homeserver echoes it, then queued to the bridge, which
// hands it to the network connector; the outcome comes back through
// SendMessageStatus.

func (c *Connector) queue(ctx context.Context, roomID id.RoomID, evtType event.Type, content any, store bool) (id.EventID, error) {
	evt, err := c.prepare(ctx, roomID, evtType, content, store, albumPart{})
	if err != nil {
		return "", err
	}
	msg, _ := evt.Content.Parsed.(*event.MessageEventContent)
	switch {
	case !store:
		go c.Bridge.QueueMatrixEvent(c.Log.WithContext(context.Background()), evt)
	case msg != nil && msg.RelatesTo.GetReplaceID() == "":
		c.enqueue(roomID, []id.EventID{evt.ID}, func() { c.send(evt) })
	default: // edits, reactions
		go c.pass(evt)
	}
	return evt.ID, nil
}

// prepare makes the event, and stores it as being sent
func (c *Connector) prepare(ctx context.Context, roomID id.RoomID, evtType event.Type, content any, store bool, album albumPart) (*event.Event, error) {
	r, err := c.Store.Room(ctx, string(roomID))
	if err != nil {
		return nil, err
	} else if r == nil {
		return nil, fmt.Errorf("no such room %s", roomID)
	}
	raw, err := json.Marshal(content)
	if err != nil {
		return nil, err
	}
	evt := &event.Event{
		ID:        newEventID(c.Server),
		RoomID:    roomID,
		Sender:    c.MeMXID(),
		Type:      evtType,
		Timestamp: c.moment(),
	}
	evt.Content.VeryRaw = raw
	if err = evt.Content.ParseRaw(evtType); err != nil {
		return nil, err
	}
	if store {
		ec := event.Content{VeryRaw: raw}
		_ = ec.ParseRaw(evtType)
		if err = c.storeEvent(ctx, evt.ID, roomID, evt.Sender, evtType, &ec, evt.Timestamp, true, album); err != nil {
			return nil, err
		}
		_ = c.Store.SetStatus(ctx, string(evt.ID), "sending", "")
		c.notifyEvent(ctx, string(evt.ID))
	}
	return evt, nil
}

// Retry sends messages that did not go out once more, in the order given.
// Each keeps its event id, by which the bridge knows one that the network
// has got after all, and does not send it twice. Returns how many it took.
func (c *Connector) Retry(ctx context.Context, eventIDs []string) (int, error) {
	var evts []*event.Event
	for _, eventID := range eventIDs {
		e, err := c.Store.Requeue(ctx, eventID, c.moment())
		if err != nil {
			return len(evts), err
		} else if e == nil {
			continue
		}
		evtType := event.EventMessage
		if e.Type == event.EventSticker.Type {
			evtType = event.EventSticker
		}
		evt := &event.Event{
			ID:        id.EventID(e.ID),
			RoomID:    id.RoomID(e.RoomID),
			Sender:    c.MeMXID(),
			Type:      evtType,
			Timestamp: e.TS,
		}
		evt.Content.VeryRaw = e.Content
		if err = evt.Content.ParseRaw(evtType); err != nil {
			_ = c.Store.SetStatus(ctx, e.ID, "failed", err.Error())
			c.notifyEvent(ctx, e.ID)
			continue
		}
		c.notifyEvent(ctx, e.ID)
		c.notifyRoom(ctx, e.RoomID)
		evts = append(evts, evt)
	}
	for _, evt := range evts {
		c.enqueue(evt.RoomID, []id.EventID{evt.ID}, func() { c.send(evt) })
	}
	return len(evts), nil
}

// pass gives a stored message to the bridge; if it won't have it, that is
// its status
func (c *Connector) pass(evt *event.Event) {
	ctx := c.Log.WithContext(context.Background())
	res := c.Bridge.QueueMatrixEvent(ctx, evt)
	if !res.Success && !res.Queued && res.Error != nil {
		st := bridgev2.WrapErrorInStatus(res.Error)
		c.SendMessageStatus(ctx, &st, bridgev2.StatusEventInfoFromEvent(evt))
	} else if !res.Queued {
		// all done, and said if there was anything to say
		c.ended(evt.ID, res.Success)
	}
}

func replyRelation(content *event.MessageEventContent, replyTo string) {
	if replyTo != "" {
		content.RelatesTo = (&event.RelatesTo{}).SetReplyTo(id.EventID(replyTo))
	}
}

func (c *Connector) SendText(ctx context.Context, roomID, text, html, replyTo string) (id.EventID, error) {
	content := &event.MessageEventContent{MsgType: event.MsgText, Body: text}
	if html != "" {
		content.Format = event.FormatHTML
		content.FormattedBody = html
	}
	replyRelation(content, replyTo)
	return c.queue(ctx, id.RoomID(roomID), event.EventMessage, content, true)
}

type MediaInfo struct {
	Path     string
	Mime     string
	Kind     string // image, video, audio, voice, file, sticker
	Caption  string
	Width    int
	Height   int
	Duration int // ms
	Waveform []int
	ReplyTo  string
}

func (c *Connector) SendMedia(ctx context.Context, roomID string, m MediaInfo) (id.EventID, error) {
	content, evtType, err := c.mediaContent(ctx, m)
	if err != nil {
		return "", err
	}
	return c.queue(ctx, id.RoomID(roomID), evtType, content, true)
}

// mediaContent keeps a copy of the file and says what a message with it holds
func (c *Connector) mediaContent(ctx context.Context, m MediaInfo) (*event.MessageEventContent, event.Type, error) {
	uri, size, err := c.SaveLocalFile(ctx, m.Path, m.Mime)
	if err != nil {
		return nil, event.Type{}, err
	}
	name := baseName(m.Path)
	content := &event.MessageEventContent{
		Body: name,
		URL:  uri,
		Info: &event.FileInfo{MimeType: m.Mime, Size: int(size), Width: m.Width, Height: m.Height, Duration: m.Duration},
	}
	if m.Caption != "" {
		content.Body = m.Caption
		content.FileName = name
	}
	evtType := event.EventMessage
	switch m.Kind {
	case "image":
		content.MsgType = event.MsgImage
	case "video":
		content.MsgType = event.MsgVideo
	case "audio":
		content.MsgType = event.MsgAudio
	case "voice":
		content.MsgType = event.MsgAudio
		content.MSC3245Voice = &event.MSC3245Voice{}
		content.MSC1767Audio = &event.MSC1767Audio{Duration: m.Duration, Waveform: m.Waveform}
	case "sticker":
		evtType = event.EventSticker
	default:
		content.MsgType = event.MsgFile
	}
	replyRelation(content, m.ReplyTo)
	return content, evtType, nil
}

func (c *Connector) Edit(ctx context.Context, roomID, target, text string) (id.EventID, error) {
	// (one deleted meanwhile, on the phone say: its new words would go out)
	if e, err := c.Store.Event(ctx, target); err != nil {
		return "", err
	} else if e == nil || e.Redacted {
		return "", errors.New("the message is no longer there")
	} else if e.Sender != string(c.MeMXID()) {
		return "", errors.New("somebody else's message can't be changed")
	}
	content := &event.MessageEventContent{MsgType: event.MsgText, Body: " * " + text,
		NewContent: &event.MessageEventContent{MsgType: event.MsgText, Body: text}}
	content.RelatesTo = (&event.RelatesTo{}).SetReplace(id.EventID(target))
	return c.queue(ctx, id.RoomID(roomID), event.EventMessage, content, true)
}

func (c *Connector) React(ctx context.Context, roomID, target, key string) (id.EventID, error) {
	content := &event.ReactionEventContent{RelatesTo: event.RelatesTo{
		Type: event.RelAnnotation, EventID: id.EventID(target), Key: key}}
	return c.queue(ctx, id.RoomID(roomID), event.EventReaction, content, true)
}

// Unreact takes back the local user's reaction key on target
func (c *Connector) Unreact(ctx context.Context, roomID, target, key string) error {
	ev, err := c.Store.MyReaction(ctx, target, string(c.MeMXID()), key)
	if err != nil {
		return err
	} else if ev == "" {
		return nil
	}
	return c.Redact(ctx, roomID, ev)
}

func (c *Connector) Redact(ctx context.Context, roomID, target string) error {
	content := &event.RedactionEventContent{Redacts: id.EventID(target)}
	if _, err := c.queue(ctx, id.RoomID(roomID), event.EventRedaction, content, false); err != nil {
		return err
	}
	c.redact(ctx, id.EventID(target))
	return nil
}

func (c *Connector) MarkReadUpTo(ctx context.Context, roomID, eventID string) error {
	e, err := c.Store.Event(ctx, eventID)
	if err != nil {
		return err
	}
	ts := time.Now().UnixMilli()
	if e != nil {
		ts = e.TS
	}
	if err = c.Store.MarkRead(ctx, roomID, ts, string(c.MeMXID())); err != nil {
		return err
	}
	c.notifyRoom(ctx, roomID)
	evt := &event.Event{
		RoomID: id.RoomID(roomID),
		Type:   event.EphemeralEventReceipt,
		Content: event.Content{Parsed: &event.ReceiptEventContent{
			id.EventID(eventID): {event.ReceiptTypeRead: {c.MeMXID(): {Timestamp: time.Now()}}},
		}},
	}
	evt.Mautrix.EventSource = event.SourceEphemeral
	go c.Bridge.QueueMatrixEvent(c.Log.WithContext(context.Background()), evt)
	return nil
}

func (c *Connector) Typing(ctx context.Context, roomID string, typing bool) {
	var users []id.UserID
	if typing {
		users = []id.UserID{c.MeMXID()}
	}
	evt := &event.Event{
		RoomID:  id.RoomID(roomID),
		Type:    event.EphemeralEventTyping,
		Content: event.Content{Parsed: &event.TypingEventContent{UserIDs: users}},
	}
	evt.Mautrix.EventSource = event.SourceEphemeral
	go c.Bridge.QueueMatrixEvent(c.Log.WithContext(context.Background()), evt)
}

func baseName(path string) string {
	for i := len(path) - 1; i >= 0; i-- {
		if path[i] == '/' {
			return path[i+1:]
		}
	}
	return path
}

// SetRoomName: a new name for a room, given to the network as m.room.name
// (a group made without one, e.g. on Messenger, gets it this way)
func (c *Connector) SetRoomName(ctx context.Context, roomID id.RoomID, name string) error {
	raw, err := json.Marshal(&event.RoomNameEventContent{Name: name})
	if err != nil {
		return err
	}
	evt := &event.Event{
		ID:        newEventID(c.Server),
		RoomID:    roomID,
		Sender:    c.MeMXID(),
		Type:      event.StateRoomName,
		StateKey:  ptr.Ptr(""),
		Timestamp: time.Now().UnixMilli(),
	}
	evt.Content.VeryRaw = raw
	if err = evt.Content.ParseRaw(event.StateRoomName); err != nil {
		return err
	}
	if err = c.Store.SetRoomField(ctx, string(roomID), "name", name); err != nil {
		return err
	}
	c.notifyRoom(ctx, string(roomID))
	go c.Bridge.QueueMatrixEvent(c.Log.WithContext(context.Background()), evt)
	return nil
}

// Forward sends a stored message again, into another room: its content as
// it stands now (the newest edit), without reply or edit relations. Media
// keeps its mxc:// URI, which the store still holds.
func (c *Connector) Forward(ctx context.Context, eventID, toRoom string) (id.EventID, error) {
	e, err := c.Store.Event(ctx, eventID)
	if err != nil {
		return "", err
	} else if e == nil || e.Redacted {
		return "", fmt.Errorf("no such message %s", eventID)
	}
	raw := e.Content
	if len(e.Edited) > 0 {
		raw = e.Edited
	}
	var content map[string]any
	if err = json.Unmarshal(raw, &content); err != nil {
		return "", err
	}
	if nc, ok := content["m.new_content"].(map[string]any); ok {
		content = nc
	}
	delete(content, "m.relates_to")
	delete(content, "m.new_content")
	delete(content, "km.forwarded")
	evtType := event.EventMessage
	if e.Type == event.EventSticker.Type {
		evtType = event.EventSticker
	} else if e.Type != event.EventMessage.Type {
		return "", fmt.Errorf("%s can't be forwarded", e.Type)
	}
	return c.queue(ctx, id.RoomID(toRoom), evtType, content, true)
}

// SetAccountData: the user's own settings of a room (tags, mute, marked
// unread), as a Matrix client puts them in its account data. The store gets
// them at once; the bridge passes them on to the network.
func (c *Connector) SetAccountData(ctx context.Context, roomID string, evtType event.Type, content any) error {
	r, err := c.Store.Room(ctx, roomID)
	if err != nil {
		return err
	} else if r == nil {
		return fmt.Errorf("no such room %s", roomID)
	}
	raw, err := json.Marshal(content)
	if err != nil {
		return err
	}
	evt := &event.Event{
		ID:        newEventID(c.Server),
		RoomID:    id.RoomID(roomID),
		Sender:    c.MeMXID(),
		Type:      evtType,
		Timestamp: time.Now().UnixMilli(),
	}
	evt.Type.Class = event.AccountDataEventType
	evt.Content.VeryRaw = raw
	if err = evt.Content.ParseRaw(evt.Type); err != nil {
		return err
	}
	switch v := evt.Content.Parsed.(type) {
	case *event.TagEventContent:
		tags := make([]string, 0, len(v.Tags))
		for t := range v.Tags {
			tags = append(tags, string(t))
		}
		err = c.Store.SetRoomField(ctx, roomID, "tags", joinTags(tags))
	case *event.BeeperMuteEventContent:
		until := v.MutedUntil
		if until < 0 {
			until = event.MutedForever.UnixMilli()
		}
		err = c.Store.SetRoomField(ctx, roomID, "muted_until", until)
	case *event.MarkedUnreadEventContent:
		err = c.Store.SetRoomField(ctx, roomID, "marked_unread", b2i(v.Unread))
	}
	if err != nil {
		return err
	}
	c.notifyRoom(ctx, roomID)
	go c.Bridge.QueueMatrixEvent(c.Log.WithContext(context.Background()), evt)
	return nil
}

func joinTags(tags []string) string {
	out := ""
	for i, t := range tags {
		if i > 0 {
			out += ","
		}
		out += t
	}
	return out
}
