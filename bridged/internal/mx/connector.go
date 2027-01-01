// Package mx is the Matrix side of a bridgev2 bridge without Matrix: the
// bridge core talks to MatrixConnector and MatrixAPI, and here those calls
// land in a local store (rooms, members, timeline, media) and go out to the
// app as updates, instead of going to a homeserver. Events the app sends
// come back in as Matrix events through Bridge.QueueMatrixEvent, so the
// network connectors handle them exactly as in a real bridge.
package mx

import (
	"context"
	"crypto/sha256"
	"encoding/base64"
	"fmt"
	"strings"
	"sync"
	"time"

	"github.com/rs/zerolog"

	"maunium.net/go/mautrix"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/bridgev2/status"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"

	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

// Update is one change pushed to the app: Kind names it, the rest is its data
type Update map[string]any

type Notifier interface {
	Notify(u Update)
}

type Connector struct {
	Network  string // "messenger", ...
	Server   string // the fake server name of the ids, "<network>.kmessaging"
	Store    *store.Store
	MediaDir string
	Notifier Notifier
	Log      zerolog.Logger

	Bridge *bridgev2.Bridge
	// the network's own albums, where it has them (internal/album)
	Together Together

	bot     *Intent
	me      *Intent
	ghostMu sync.Mutex
	ghosts  map[networkid.UserID]*Intent

	out outgoing

	stateMu sync.Mutex
	states  map[networkid.UserLoginID]status.BridgeState
}

var (
	_ bridgev2.MatrixConnector                       = (*Connector)(nil)
	_ bridgev2.MatrixConnectorWithArbitraryRoomState = (*Connector)(nil)
)

// MeMXID: the one local user, owner of every login
func (c *Connector) MeMXID() id.UserID { return id.UserID("@me:" + c.Server) }

func (c *Connector) Init(br *bridgev2.Bridge) {
	c.Bridge = br
	c.ghosts = map[networkid.UserID]*Intent{}
	c.states = map[networkid.UserLoginID]status.BridgeState{}
	c.bot = &Intent{c: c, mxid: id.UserID("@bridgebot:" + c.Server), kind: kindBot}
	c.me = &Intent{c: c, mxid: c.MeMXID(), kind: kindUser}
}

func (c *Connector) BotIntent() bridgev2.MatrixAPI { return c.bot }

func (c *Connector) Start(ctx context.Context) error { return nil }
func (c *Connector) PreStop()                        {}
func (c *Connector) Stop()                           {}

func (c *Connector) GetCapabilities() *bridgev2.MatrixCapabilities {
	return &bridgev2.MatrixCapabilities{
		AutoJoinInvites:       true,
		BatchSending:          true,
		ArbitraryMemberChange: true,
	}
}

// ghost ids: "@g_<base64url(network id)>:<server>"

func (c *Connector) FormatGhostMXID(userID networkid.UserID) id.UserID {
	return id.UserID("@g_" + base64.RawURLEncoding.EncodeToString([]byte(userID)) + ":" + c.Server)
}

func (c *Connector) ParseGhostMXID(userID id.UserID) (networkid.UserID, bool) {
	local, server, err := userID.Parse()
	if err != nil || server != c.Server || !strings.HasPrefix(local, "g_") {
		return "", false
	}
	raw, err := base64.RawURLEncoding.DecodeString(local[2:])
	if err != nil {
		return "", false
	}
	return networkid.UserID(raw), true
}

func (c *Connector) GhostIntent(userID networkid.UserID) bridgev2.MatrixAPI {
	c.ghostMu.Lock()
	defer c.ghostMu.Unlock()
	in := c.ghosts[userID]
	if in == nil {
		in = &Intent{c: c, mxid: c.FormatGhostMXID(userID), kind: kindGhost}
		c.ghosts[userID] = in
	}
	return in
}

// NewUserIntent: the double puppet of the local user. Messages the user sends
// from another device arrive through it, as the user's own.
func (c *Connector) NewUserIntent(ctx context.Context, userID id.UserID, accessToken string) (bridgev2.MatrixAPI, string, error) {
	if userID != c.MeMXID() {
		return nil, accessToken, fmt.Errorf("unknown local user %s", userID)
	}
	if accessToken == "" {
		accessToken = "local"
	}
	return c.me, accessToken, nil
}

func (c *Connector) SendBridgeStatus(ctx context.Context, state *status.BridgeState) error {
	c.stateMu.Lock()
	c.states[state.RemoteID] = *state
	c.stateMu.Unlock()
	c.Notifier.Notify(Update{
		"update":  "state",
		"network": c.Network,
		"login":   string(state.RemoteID),
		"state":   string(state.StateEvent),
		"error":   string(state.Error),
		"message": state.Message,
		"name":    state.RemoteName,
	})
	return nil
}

// LoginStates: the last state of every login
func (c *Connector) LoginStates() map[networkid.UserLoginID]status.BridgeState {
	c.stateMu.Lock()
	defer c.stateMu.Unlock()
	out := make(map[networkid.UserLoginID]status.BridgeState, len(c.states))
	for k, v := range c.states {
		out[k] = v
	}
	return out
}

func (c *Connector) SendMessageStatus(ctx context.Context, st *bridgev2.MessageStatus, evt *bridgev2.MessageStatusEventInfo) {
	if evt == nil || evt.SourceEventID == "" {
		return
	}
	stat := "sent"
	msg := ""
	switch st.Status {
	case event.MessageStatusSuccess:
		stat = "sent"
	case event.MessageStatusPending:
		stat = "sending"
	default:
		stat = "failed"
		msg = st.Message
		if msg == "" && st.InternalError != nil {
			msg = st.InternalError.Error()
		}
	}
	if err := c.Store.SetStatus(ctx, string(evt.SourceEventID), stat, msg); err != nil {
		c.Log.Err(err).Msg("Failed to store message status")
	}
	c.notifyEvent(ctx, string(evt.SourceEventID))
	// the chat list shows it too
	c.notifyRoom(ctx, string(evt.RoomID))
	if stat != "sending" {
		c.ended(evt.SourceEventID, stat == "sent")
	}
}

// direct media is off: media is downloaded and kept locally
func (c *Connector) GenerateContentURI(ctx context.Context, mediaID networkid.MediaID) (id.ContentURIString, error) {
	return "", bridgev2.ErrDirectMediaNotEnabled
}

func (c *Connector) ParseContentURI(ctx context.Context, contentURI id.ContentURIString) (networkid.MediaID, error) {
	return nil, bridgev2.ErrDirectMediaNotEnabled
}

func (c *Connector) GetPowerLevels(ctx context.Context, roomID id.RoomID) (*event.PowerLevelsEventContent, error) {
	pl := &event.PowerLevelsEventContent{}
	pl.Users = map[id.UserID]int{c.bot.mxid: 100, c.me.mxid: 100}
	return pl, nil
}

func (c *Connector) GetMembers(ctx context.Context, roomID id.RoomID) (map[id.UserID]*event.MemberEventContent, error) {
	list, err := c.Store.Members(ctx, string(roomID))
	if err != nil {
		return nil, err
	}
	out := make(map[id.UserID]*event.MemberEventContent, len(list))
	for _, m := range list {
		out[id.UserID(m.UserID)] = &event.MemberEventContent{
			Membership:  event.Membership(m.Membership),
			Displayname: m.Name,
			AvatarURL:   id.ContentURIString(m.Avatar),
		}
	}
	return out, nil
}

func (c *Connector) GetMemberInfo(ctx context.Context, roomID id.RoomID, userID id.UserID) (*event.MemberEventContent, error) {
	m, err := c.Store.Member(ctx, string(roomID), string(userID))
	if err != nil || m == nil {
		return nil, err
	}
	return &event.MemberEventContent{
		Membership:  event.Membership(m.Membership),
		Displayname: m.Name,
		AvatarURL:   id.ContentURIString(m.Avatar),
	}, nil
}

func (c *Connector) GetStateEvent(ctx context.Context, roomID id.RoomID, eventType event.Type, stateKey string) (*event.Event, error) {
	r, err := c.Store.Room(ctx, string(roomID))
	if err != nil || r == nil {
		return nil, err
	}
	var content any
	switch eventType {
	case event.StateRoomName:
		content = &event.RoomNameEventContent{Name: r.Name}
	case event.StateTopic:
		content = &event.TopicEventContent{Topic: r.Topic}
	case event.StateRoomAvatar:
		content = &event.RoomAvatarEventContent{URL: id.ContentURIString(r.Avatar)}
	case event.StateMember:
		mc, err := c.GetMemberInfo(ctx, roomID, id.UserID(stateKey))
		if err != nil || mc == nil {
			return nil, err
		}
		content = mc
	default:
		return nil, nil
	}
	sk := stateKey
	return &event.Event{Type: eventType, RoomID: roomID, StateKey: &sk, Content: event.Content{Parsed: content}}, nil
}

func (c *Connector) BatchSend(ctx context.Context, roomID id.RoomID, req *mautrix.ReqBeeperBatchSend, extras []*bridgev2.MatrixSendExtra) (*mautrix.RespBeeperBatchSend, error) {
	resp := &mautrix.RespBeeperBatchSend{EventIDs: make([]id.EventID, len(req.Events))}
	// (the app need not read again what it shows when all this is older)
	var lastTS int64
	albums := albumsOf(extras)
	for i, evt := range req.Events {
		if evt.ID == "" {
			evt.ID = newEventID(c.Server)
		}
		ts := evt.Timestamp
		if ts == 0 {
			ts = time.Now().UnixMilli()
		}
		evt.RoomID = roomID
		var album albumPart
		if i < len(albums) {
			album = albums[i]
		}
		if err := c.storeEvent(ctx, evt.ID, roomID, evt.Sender, evt.Type, &evt.Content, ts, false, album); err != nil {
			return nil, err
		}
		resp.EventIDs[i] = evt.ID
		if ts > lastTS {
			lastTS = ts
		}
	}
	if req.MarkReadBy == c.MeMXID() && lastTS > 0 {
		_ = c.Store.MarkRead(ctx, string(roomID), lastTS, string(c.MeMXID()))
	}
	c.notifyRoom(ctx, string(roomID))
	c.Notifier.Notify(Update{"update": "history", "network": c.Network, "room": string(roomID), "until": lastTS})
	return resp, nil
}

func (c *Connector) GenerateDeterministicRoomID(key networkid.PortalKey) id.RoomID {
	return id.RoomID("!" + hashID(string(key.ID), string(key.Receiver)) + ":" + c.Server)
}

func (c *Connector) GenerateDeterministicEventID(roomID id.RoomID, key networkid.PortalKey, messageID networkid.MessageID, partID networkid.PartID) id.EventID {
	return id.EventID("$" + hashID(string(roomID), string(messageID), string(partID)) + ":" + c.Server)
}

func (c *Connector) GenerateReactionEventID(roomID id.RoomID, target *database.Message, sender networkid.UserID, emojiID networkid.EmojiID) id.EventID {
	return id.EventID("$" + hashID(string(roomID), string(target.ID), string(target.PartID), "react", string(sender), string(emojiID)) + ":" + c.Server)
}

func (c *Connector) ServerName() string { return c.Server }

func hashID(parts ...string) string {
	h := sha256.Sum256([]byte(strings.Join(parts, "\x00")))
	return base64.RawURLEncoding.EncodeToString(h[:18])
}
