package api

import (
	"context"
	"encoding/json"
	"sync"
	"time"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/id"
)

// What a network has before the oldest message kept here, a part at a time,
// when it is asked for: after a login only so much of each chat is fetched
// (Backfill.Queue in network.go). The bridge's own bookkeeping is used, one
// backfill task a chat; it knows "done" for both "that was all there is" and
// "as much as may be fetched unasked".

// in a store's kv, by room: nothing older is left, or the phone was asked
const (
	olderKey   = "older:"
	olderNone  = "none"
	olderAsked = "asked"
)

type olderReply struct {
	// ask again: there may be more
	More bool `json:"more"`
	// the phone was asked; what it sends comes as a "history" update
	Pending bool `json:"pending"`
}

// rooms something older is being fetched for
type olderRuns struct {
	mu    sync.Mutex
	rooms map[id.RoomID]bool
}

func (o *olderRuns) begin(room id.RoomID) bool {
	o.mu.Lock()
	defer o.mu.Unlock()
	if o.rooms[room] {
		return false
	}
	if o.rooms == nil {
		o.rooms = map[id.RoomID]bool{}
	}
	o.rooms[room] = true
	return true
}

func (o *olderRuns) end(room id.RoomID) {
	o.mu.Lock()
	defer o.mu.Unlock()
	delete(o.rooms, room)
}

func (s *Server) older(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[roomParams](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	room := id.RoomID(p.Room)
	if !n.olderRuns.begin(room) {
		return olderReply{More: true, Pending: true}, nil
	}
	defer n.olderRuns.end(room)
	ctx, cancel := context.WithTimeout(n.Log.WithContext(ctx), 3*time.Minute)
	defer cancel()
	return n.older(ctx, room)
}

func (n *Network) older(ctx context.Context, room id.RoomID) (olderReply, error) {
	none, key := olderReply{}, olderKey+string(room)
	was := n.Store.Get(ctx, key)
	if was == olderNone {
		return none, nil
	}
	portal, err := n.Bridge.GetPortalByMXID(ctx, room)
	if err != nil {
		return none, err
	} else if portal == nil {
		return none, errf("no_room", "no room %q", room)
	}
	logins, err := n.Bridge.GetUserLoginsInPortal(ctx, portal.PortalKey)
	if err != nil {
		return none, err
	}
	var login *bridgev2.UserLogin
	for _, l := range logins {
		if l.Client != nil && l.Client.IsLoggedIn() {
			login = l
			break
		}
	}
	if login == nil {
		return olderReply{More: true}, errf("not_connected", "not connected to %s", n.Display)
	}
	if _, ok := login.Client.(bridgev2.BackfillingNetworkAPI); !ok {
		return none, nil
	}

	most := n.Bridge.Config.Backfill.Queue.MaxBatches
	// (a part may hold only what is here already: then the next)
	for range 4 {
		task, err := n.Bridge.DB.BackfillTask.GetNextForPortal(ctx, portal.PortalKey, true)
		if err != nil {
			return none, err
		} else if task == nil {
			// a chat its network gives no history of
			return none, nil
		} else if task.UserLoginID == "" {
			if err = n.Bridge.DB.BackfillTask.EnsureExists(ctx, portal.PortalKey, login.ID); err != nil {
				return none, err
			}
			continue
		}
		if task.IsDone && was == olderAsked && task.BatchCount == most-1 {
			// the phone's answer said that this was the last
			return none, n.Store.Set(ctx, key, olderNone)
		}
		before, err := n.Bridge.DB.Message.CountMessagesInPortal(ctx, portal.PortalKey)
		if err != nil {
			return none, err
		}
		cursor, dispatched := task.Cursor, task.DispatchedAt
		// one part, and room for one more: what the bridge makes of "done"
		// after it is then the network's word, not the limit
		task.BatchCount, task.IsDone, task.QueueDone = most-2, false, false
		failed := n.Bridge.DoBackfillTask(ctx, task)
		if err = ctx.Err(); err != nil {
			return olderReply{More: true}, err
		}
		if task.DispatchedAt.Equal(dispatched) {
			// the queue was at it just now
			continue
		}
		// (put off for a day by the bridge: the phone was asked)
		pending := !failed && task.BatchCount == most-2 && time.Until(task.NextDispatchMinTS) > 2*time.Hour
		more := !task.IsDone
		// back to "as much as may be fetched unasked", for the queue
		task.IsDone, task.QueueDone = true, true
		if !pending {
			task.BatchCount = most
		}
		if err = n.Bridge.DB.BackfillTask.Update(ctx, task); err != nil {
			return none, err
		}
		if pending {
			return olderReply{More: true, Pending: true}, n.Store.Set(ctx, key, olderAsked)
		}
		after, err := n.Bridge.DB.Message.CountMessagesInPortal(ctx, portal.PortalKey)
		if err != nil {
			return none, err
		}
		switch {
		case failed && task.Cursor == cursor:
			return olderReply{More: true}, errf("not_fetched", "%s did not give older messages", n.Display)
		case !failed && !more:
			return none, n.Store.Set(ctx, key, olderNone)
		case after > before:
			return olderReply{More: true}, nil
		}
	}
	return olderReply{More: true}, nil
}
