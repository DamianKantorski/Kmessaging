package api

import (
	"context"
	"encoding/json"
	"fmt"
	"sync"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/appstate"
	"go.mau.fi/whatsmeow/proto/waSyncAction"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
	"google.golang.org/protobuf/proto"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/id"

	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"go.mau.fi/mautrix-whatsapp/pkg/waid"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

// What WhatsApp has and a Matrix client doesn't (stars, deleting a message
// for me only, presence, "played"): straight through the connector's
// whatsmeow client.

// waClient: the WhatsApp login's client, connected
func (n *Network) waClient() (*waconnector.WhatsAppClient, error) {
	login, err := n.defaultLogin()
	if err != nil {
		return nil, err
	}
	wc, ok := login.Client.(*waconnector.WhatsAppClient)
	if !ok {
		return nil, errf("unsupported", "%s has no such thing", n.Display)
	}
	if wc.Client == nil || !wc.Client.IsConnected() {
		return nil, errf("unavailable", "not connected to %s", n.Display)
	}
	return wc, nil
}

// waMessage: the WhatsApp key of one of our events
type waMessage struct {
	Chat, Sender types.JID
	ID           types.MessageID
	FromMe       bool
	Timestamp    time.Time
}

func (n *Network) waMessage(ctx context.Context, wc *waconnector.WhatsAppClient, eventID string) (*waMessage, error) {
	msg, err := n.Bridge.DB.Message.GetPartByMXID(ctx, id.EventID(eventID))
	if err != nil {
		return nil, err
	} else if msg == nil {
		return nil, errf("not_found", "%s doesn't know that message (yet)", n.Display)
	}
	parsed, err := waid.ParseMessageID(msg.ID)
	if err != nil {
		return nil, errf("unsupported", "%s can't do that to this message", n.Display)
	}
	me := wc.Client.Store.GetJID().ToNonAD()
	lid := wc.Client.Store.GetLID().ToNonAD()
	fromMe := parsed.Sender.User == me.User || (!lid.IsEmpty() && parsed.Sender.User == lid.User)
	return &waMessage{Chat: parsed.Chat, Sender: parsed.Sender, ID: parsed.ID, FromMe: fromMe, Timestamp: msg.Timestamp}, nil
}

type eventParams struct {
	Network string `json:"network"`
	Event   string `json:"event"`
}

// star: a message starred on the phone too
func (s *Server) star(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		eventParams
		Starred bool `json:"starred"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	wc, err := n.waClient()
	if err != nil {
		return nil, err
	}
	m, err := n.waMessage(ctx, wc, p.Event)
	if err != nil {
		return nil, err
	}
	if err = wc.Client.SendAppState(ctx, appstate.BuildStar(m.Chat, m.Sender, m.ID, m.FromMe, p.Starred)); err != nil {
		return nil, err
	}
	if err = n.Store.SetStarred(ctx, p.Event, p.Starred); err != nil {
		return nil, err
	}
	n.MX.NotifyEvent(ctx, p.Event)
	return map[string]any{}, nil
}

// deleteForMe: a message gone from this account's devices, not the others'
func (s *Server) deleteForMe(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[eventParams](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	wc, err := n.waClient()
	if err != nil {
		return nil, err
	}
	m, err := n.waMessage(ctx, wc, p.Event)
	if err != nil {
		return nil, err
	}
	fromMe, sender := "0", "0"
	if m.FromMe {
		fromMe = "1"
	}
	if m.Chat.Server == types.GroupServer && !m.FromMe {
		sender = m.Sender.String()
	}
	patch := appstate.PatchInfo{
		Type: appstate.WAPatchRegularHigh,
		Mutations: []appstate.MutationInfo{{
			Index:   []string{appstate.IndexDeleteMessageForMe, m.Chat.String(), m.ID, fromMe, sender},
			Version: 3,
			Value: &waSyncAction.SyncActionValue{DeleteMessageForMeAction: &waSyncAction.DeleteMessageForMeAction{
				DeleteMedia:      proto.Bool(true),
				MessageTimestamp: proto.Int64(m.Timestamp.UnixMilli()),
			}},
		}},
	}
	if err = wc.Client.SendAppState(ctx, patch); err != nil {
		return nil, err
	}
	return map[string]any{}, n.MX.RemoveEvent(ctx, p.Event)
}

// played: a voice message listened to (the sender sees the blue microphone)
func (s *Server) played(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[eventParams](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	wc, err := n.waClient()
	if err != nil {
		return nil, err
	}
	m, err := n.waMessage(ctx, wc, p.Event)
	if err != nil || m.FromMe {
		return map[string]any{}, err
	}
	return map[string]any{}, wc.Client.MarkRead(ctx, []types.MessageID{m.ID}, time.Now(), m.Chat, m.Sender, types.ReceiptTypePlayed)
}

// session: the app is in front (or not), and the chat on show. WhatsApp
// shows us online then, and only then tells us who else is and who's
// typing; Messenger's encrypted chats (WhatsApp's protocol) the same, through
// the connector's "viewing a chat" (online while one of them is open)
func (s *Server) session(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Focused bool   `json:"focused"`
		Network string `json:"network"`
		Room    string `json:"room"`
	}](raw)
	if err != nil {
		return nil, err
	}
	for _, n := range s.Networks {
		if n.Failed != "" {
			continue
		}
		if wc, err := n.waClient(); err == nil {
			state := types.PresenceUnavailable
			if p.Focused {
				state = types.PresenceAvailable
			}
			_ = wc.Client.SendPresence(ctx, state)
			continue
		}
		if p.Focused && p.Network == n.Name && p.Room != "" {
			n.freshen(id.RoomID(p.Room))
		}
		login, err := n.defaultLogin()
		if err != nil || !login.Client.IsLoggedIn() {
			continue
		}
		viewing, ok := login.Client.(bridgev2.ChatViewingNetworkAPI)
		if !ok {
			continue
		}
		var portal *bridgev2.Portal
		if p.Focused && p.Network == n.Name && p.Room != "" {
			portal, _ = n.Bridge.GetPortalByMXID(ctx, id.RoomID(p.Room))
		}
		_ = viewing.HandleMatrixViewingChat(ctx, &bridgev2.MatrixViewingChat{Portal: portal})
	}
	return map[string]any{}, nil
}

// presenceWatch: who of the DMs open in the app is online; one handler per
// whatsmeow client (the connector makes a new one when it reconnects)
type presenceWatch struct {
	mu      sync.Mutex
	clients map[*whatsmeow.Client]bool
	rooms   map[types.JID]string // user -> DM room
}

func (n *Network) watchPresence(wc *waconnector.WhatsAppClient, notify func(mx.Update)) *presenceWatch {
	n.presenceOnce.Do(func() {
		n.presence = &presenceWatch{clients: map[*whatsmeow.Client]bool{}, rooms: map[types.JID]string{}}
	})
	w := n.presence
	w.mu.Lock()
	defer w.mu.Unlock()
	if !w.clients[wc.Client] {
		w.clients[wc.Client] = true
		wc.Client.AddEventHandler(func(evt any) {
			pr, ok := evt.(*events.Presence)
			if !ok {
				return
			}
			w.mu.Lock()
			room := w.rooms[pr.From.ToNonAD()]
			w.mu.Unlock()
			if room == "" {
				return
			}
			u := mx.Update{"update": "presence", "network": n.Name, "room": room, "online": !pr.Unavailable}
			if !pr.LastSeen.IsZero() {
				u["last_seen"] = pr.LastSeen.UnixMilli()
			}
			notify(u)
		})
	}
	return w
}

// presenceSubscribe: tell us when the person of this DM comes and goes
func (s *Server) presenceSubscribe(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	wc, err := n.waClient()
	if err != nil {
		return map[string]any{"unsupported": true}, nil
	}
	portal, err := n.Bridge.GetPortalByMXID(ctx, id.RoomID(p.Room))
	if err != nil || portal == nil {
		return nil, errf("not_found", "no such chat")
	}
	jid, err := waid.ParsePortalID(portal.ID)
	if err != nil || (jid.Server != types.DefaultUserServer && jid.Server != types.HiddenUserServer) {
		return map[string]any{"unsupported": true}, nil
	}
	w := n.watchPresence(wc, s.Notify)
	w.mu.Lock()
	w.rooms[jid.ToNonAD()] = p.Room
	w.mu.Unlock()
	if err = wc.Client.SubscribePresence(ctx, jid); err != nil {
		return nil, fmt.Errorf("presence: %w", err)
	}
	return map[string]any{}, nil
}
