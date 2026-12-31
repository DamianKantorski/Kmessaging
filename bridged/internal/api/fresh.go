package api

import (
	"context"
	"strconv"
	"time"

	"go.mau.fi/mautrix-meta/pkg/connector"
	"go.mau.fi/mautrix-meta/pkg/igconnector"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/id"
)

// Names and pictures of people on Meta's networks. WhatsApp and Signal tell
// when someone changes theirs; Instagram gives them only with a message from
// that person, Messenger with changes to its list of contacts, so that one who
// seldom writes keeps an old face. The chat being looked at asks for them, once a day.

const (
	freshKey   = "fresh:"
	freshFor   = 24 * time.Hour
	freshAgain = time.Hour // after it failed
)

// freshen: room is on show. Returns at once; the answer comes as the updates
// of people and chats do.
func (n *Network) freshen(room id.RoomID) {
	ctx := n.Bridge.BackgroundCtx
	ask := n.freshAsk
	if ask == nil {
		ask = metaPeople
	}
	key, now := freshKey+string(room), time.Now()
	n.freshMu.Lock()
	next, _ := strconv.ParseInt(n.Store.Get(ctx, key), 10, 64)
	due := now.Unix() >= next
	if due {
		// (before it is asked: the app tells of the same chat many times)
		_ = n.Store.Set(ctx, key, strconv.FormatInt(now.Add(freshFor).Unix(), 10))
	}
	n.freshMu.Unlock()
	if !due {
		return
	}
	go func() {
		ctx, cancel := context.WithTimeout(n.Log.WithContext(ctx), time.Minute)
		defer cancel()
		portal, err := n.Bridge.GetPortalByMXID(ctx, room)
		if err != nil || portal == nil {
			return
		}
		logins, _ := n.Bridge.GetUserLoginsInPortal(ctx, portal.PortalKey)
		err = bridgev2.ErrNotLoggedIn
		for _, l := range logins {
			if l.Client != nil && l.Client.IsLoggedIn() {
				err = ask(ctx, l, portal)
				break
			}
		}
		if err != nil && ctx.Err() != context.Canceled {
			n.Log.Info().Err(err).Msg("Names and pictures of a chat not refreshed")
			_ = n.Store.Set(ctx, key, strconv.FormatInt(now.Add(freshAgain).Unix(), 10))
		}
	}()
}

func metaPeople(ctx context.Context, login *bridgev2.UserLogin, portal *bridgev2.Portal) error {
	switch cl := login.Client.(type) {
	case *igconnector.IGClient:
		info, err := cl.GetChatInfo(ctx, portal)
		if err == nil && info != nil {
			portal.UpdateInfo(ctx, info, login, nil, time.Time{})
		}
		return err
	case *connector.MetaClient:
		if portal.OtherUserID == "" {
			return nil
		}
		ghost, err := login.Bridge.GetGhostByID(ctx, portal.OtherUserID)
		if err != nil {
			return err
		}
		// it is asked only about people without a name: so one is, here
		info, err := cl.GetUserInfo(ctx, &bridgev2.Ghost{Ghost: &database.Ghost{ID: ghost.ID}, Bridge: login.Bridge})
		if err == nil && info != nil {
			ghost.UpdateInfo(ctx, info)
		}
		return err
	}
	return nil
}
