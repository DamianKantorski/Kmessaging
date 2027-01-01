package api

import (
	"context"
	"encoding/json"
	"time"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"
)

const blockFor = 25 * time.Second

// block: the person of a direct chat blocked on the network, or no longer.
// Not queued as a Matrix event: the app hears whether the network did it.
func (s *Server) block(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Block   bool   `json:"block"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	portal, err := n.Bridge.GetPortalByMXID(ctx, id.RoomID(p.Room))
	if err != nil {
		return nil, err
	} else if portal == nil {
		return nil, errf("not_found", "no such room %s", p.Room)
	}
	login, _, err := portal.FindPreferredLogin(ctx, n.User, false)
	if err != nil {
		return nil, err
	} else if login == nil {
		return nil, errf("not_logged_in", "not logged in to %s", n.Display)
	}
	api, ok := login.Client.(bridgev2.UserBlockingNetworkAPI)
	if caps := login.Client.GetCapabilities(ctx, portal); !ok || caps == nil || !caps.BlockUser {
		return nil, errf("unsupported", "%s can't block this chat", n.Display)
	}
	if !login.Client.IsLoggedIn() {
		return nil, errf("unavailable", "not connected to %s", n.Display)
	}
	ctx, cancel := context.WithTimeout(n.Log.WithContext(ctx), blockFor)
	defer cancel()
	if err = api.HandleMatrixBlockUser(ctx, &bridgev2.MatrixBlockUser{
		Content: &event.BeeperBlockUserEventContent{Block: p.Block}, Portal: portal,
	}); err != nil {
		return nil, err
	}
	if portal.UserBlocked != p.Block {
		portal.UserBlocked = p.Block
		portal.UpdateBridgeInfo(ctx)
		if err = portal.Save(ctx); err != nil {
			n.Log.Err(err).Msg("blocked, but not noted with the chat")
		}
	}
	return map[string]any{}, nil
}

// readBlocked: those blocked before the store kept it, or while only the
// bridge heard of it
func (n *Network) readBlocked(ctx context.Context) error {
	rows, err := n.Bridge.DB.Query(ctx, `SELECT mxid FROM portal WHERE user_blocked = true AND mxid IS NOT NULL`)
	if err != nil {
		return err
	}
	defer rows.Close()
	var rooms []string
	for rows.Next() {
		var room string
		if err = rows.Scan(&room); err != nil {
			return err
		}
		rooms = append(rooms, room)
	}
	if err = rows.Err(); err != nil {
		return err
	}
	return n.Store.SetBlocked(ctx, rooms)
}
