package mx

import (
	"context"
	"sync"
	"time"

	"github.com/google/uuid"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"
)

// What goes out, room by room and one at a time, in the order it was sent.
// The bridge would take all of it at once and could not be told to stop:
// here a message that has not begun yet can still be taken out.

// how long the next one waits for the outcome of the one before
const outcomeTimeout = 5 * time.Minute

type outState int

const (
	outWaiting outState = iota
	outSending
)

type outItem struct {
	state outState
	room  string
	// taken back while it was on its way: undone as soon as it is there
	takeBack bool
	done     chan struct{}
}

type outgoing struct {
	mu    sync.Mutex
	items map[id.EventID]*outItem
	rooms map[id.RoomID][]func()
	last  int64
}

// moment: now, but later than the message before: the chat is ordered by
// time, and two of the same millisecond would stand in any order
func (c *Connector) moment() int64 {
	c.out.mu.Lock()
	defer c.out.mu.Unlock()
	c.out.last = max(time.Now().UnixMilli(), c.out.last+1)
	return c.out.last
}

// enqueue: the messages are this job's, which runs after the room's others
func (c *Connector) enqueue(room id.RoomID, ids []id.EventID, job func()) {
	o := &c.out
	o.mu.Lock()
	defer o.mu.Unlock()
	if o.items == nil {
		o.items = map[id.EventID]*outItem{}
		o.rooms = map[id.RoomID][]func(){}
	}
	for _, evt := range ids {
		o.items[evt] = &outItem{room: string(room), done: make(chan struct{})}
	}
	jobs, running := o.rooms[room]
	o.rooms[room] = append(jobs, job)
	if !running {
		go c.runJobs(room)
	}
}

func (c *Connector) runJobs(room id.RoomID) {
	o := &c.out
	for {
		o.mu.Lock()
		jobs := o.rooms[room]
		if len(jobs) == 0 {
			delete(o.rooms, room)
			o.mu.Unlock()
			return
		}
		o.rooms[room] = jobs[1:]
		o.mu.Unlock()
		jobs[0]()
	}
}

// begin: a message is about to be sent; false when it has been taken out
func (c *Connector) begin(evt id.EventID) bool {
	c.out.mu.Lock()
	defer c.out.mu.Unlock()
	it := c.out.items[evt]
	if it == nil {
		return false
	}
	it.state = outSending
	return true
}

// ended: the outcome of a message is known
func (c *Connector) ended(evt id.EventID, sent bool) {
	c.out.mu.Lock()
	it := c.out.items[evt]
	delete(c.out.items, evt)
	c.out.mu.Unlock()
	if it == nil {
		return
	}
	close(it.done)
	if !it.takeBack {
		return
	}
	go func() {
		ctx := c.Log.WithContext(context.Background())
		var err error
		if sent {
			err = c.Redact(ctx, it.room, string(evt))
		} else {
			err = c.drop(ctx, string(evt))
		}
		if err != nil {
			c.Log.Err(err).Stringer("event_id", evt).Msg("Failed to take back a message")
		}
	}()
}

// send gives one message to the bridge and waits for its outcome
func (c *Connector) send(evt *event.Event) {
	c.out.mu.Lock()
	it := c.out.items[evt.ID]
	c.out.mu.Unlock()
	if it == nil || !c.begin(evt.ID) {
		return
	}
	c.pass(evt)
	select {
	case <-it.done:
	case <-time.After(outcomeTimeout):
	}
}

// CancelResult: what became of a message its sender wants back
type CancelResult int

const (
	Cancelled    CancelResult = iota // it never leaves
	CancelsLater                     // it is on its way, and undone once there
	TooLate                          // it is there already
)

// OnItsWay: whether the bridge has the message and its outcome isn't known
func (c *Connector) OnItsWay(evt string) bool {
	c.out.mu.Lock()
	defer c.out.mu.Unlock()
	it := c.out.items[id.EventID(evt)]
	return it != nil && it.state == outSending
}

// settle: the outcome of a message is stored a moment before it leaves the
// queue (SendMessageStatus). Asked in between, it would be taken for one still
// on its way, and a sent message undone; so that moment is waited out.
func (c *Connector) settle(ctx context.Context, evt string) {
	c.out.mu.Lock()
	it := c.out.items[id.EventID(evt)]
	sending := it != nil && it.state == outSending
	c.out.mu.Unlock()
	if !sending {
		return
	}
	if e, err := c.Store.Event(ctx, evt); err != nil || e == nil || e.Status == "sending" {
		return
	}
	select {
	case <-it.done:
	case <-ctx.Done():
	case <-time.After(5 * time.Second):
	}
}

// Cancel takes back a message that has not gone out, or never did
func (c *Connector) Cancel(ctx context.Context, evt string) (CancelResult, error) {
	c.settle(ctx, evt)
	c.out.mu.Lock()
	if it := c.out.items[id.EventID(evt)]; it != nil {
		if it.state == outSending {
			it.takeBack = true
			c.out.mu.Unlock()
			return CancelsLater, nil
		}
		delete(c.out.items, id.EventID(evt))
		close(it.done)
	}
	c.out.mu.Unlock()
	e, err := c.Store.Event(ctx, evt)
	if err != nil {
		return Cancelled, err
	} else if e != nil && e.Status == "sent" {
		return TooLate, nil
	}
	return Cancelled, c.drop(ctx, evt)
}

// drop: a message nobody else has, out of the store
func (c *Connector) drop(ctx context.Context, evt string) error { return c.RemoveEvent(ctx, evt) }

// ---- several pictures as one message ----

// AlbumItem is one of the pictures or videos sent together
type AlbumItem struct {
	Event   *event.Event
	Content *event.MessageEventContent
	// Begin is asked right before it leaves; false: taken back meanwhile
	Begin func() bool
	// Sent (its row for the bridge's own database) or Failed: the outcome
	Sent   func(*database.Message)
	Failed func(error)
	// Gone: it is in the chat as another event (the network's echo)
	Gone func()
}

// Together sends them as the network's own album. False: it has none (in
// this chat), nothing was sent, and they go one by one.
type Together func(ctx context.Context, login *bridgev2.UserLogin, portal *bridgev2.Portal, items []*AlbumItem, replyTo *database.Message) bool

// SendAlbum: photos and videos sent together. They show as one album here
// whatever the network, and at the other end where it can.
func (c *Connector) SendAlbum(ctx context.Context, roomID string, files []MediaInfo) ([]id.EventID, error) {
	album := albumPart{ID: "km-" + uuid.NewString()}
	var evts []*event.Event
	var ids []id.EventID
	for i, m := range files {
		content, evtType, err := c.mediaContent(ctx, m)
		if err != nil {
			for _, evt := range ids {
				_ = c.drop(ctx, string(evt))
			}
			return nil, err
		}
		album.Index = i
		evt, err := c.prepare(ctx, id.RoomID(roomID), evtType, content, true, album)
		if err != nil {
			return nil, err
		}
		evts = append(evts, evt)
		ids = append(ids, evt.ID)
	}
	replyTo := ""
	if len(files) > 0 {
		replyTo = files[0].ReplyTo
	}
	c.enqueue(id.RoomID(roomID), ids, func() {
		if c.Together == nil || !c.sendTogether(id.RoomID(roomID), evts, replyTo) {
			for _, evt := range evts {
				c.send(evt)
			}
		}
	})
	return ids, nil
}

func (c *Connector) sendTogether(room id.RoomID, evts []*event.Event, replyTo string) bool {
	ctx := c.Log.WithContext(context.Background())
	portal, err := c.Bridge.GetPortalByMXID(ctx, room)
	if err != nil || portal == nil {
		return false
	}
	user, err := c.Bridge.GetUserByMXID(ctx, c.MeMXID())
	if err != nil {
		return false
	}
	login, _, err := portal.FindPreferredLogin(ctx, user, false)
	if err != nil || login == nil || !login.Client.IsLoggedIn() {
		return false
	}
	var reply *database.Message
	if replyTo != "" {
		reply, _ = c.Bridge.DB.Message.GetPartByMXID(ctx, id.EventID(replyTo))
	}
	items := make([]*AlbumItem, 0, len(evts))
	for _, evt := range evts {
		evt := evt
		items = append(items, &AlbumItem{
			Event:   evt,
			Content: evt.Content.AsMessage(),
			Begin:   func() bool { return c.begin(evt.ID) },
			Sent: func(m *database.Message) {
				m.MXID = evt.ID
				m.Room = portal.PortalKey
				m.SenderMXID = c.MeMXID()
				if m.Timestamp.IsZero() {
					m.Timestamp = time.UnixMilli(evt.Timestamp)
				}
				if reply != nil {
					m.ReplyTo.MessageID = reply.ID
					m.ReplyTo.PartID = &reply.PartID
				}
				if err := c.Bridge.DB.Message.Insert(ctx, m); err != nil {
					c.Log.Err(err).Stringer("event_id", evt.ID).Msg("Failed to note a sent message")
				}
				c.SendMessageStatus(ctx, &bridgev2.MessageStatus{Status: event.MessageStatusSuccess}, bridgev2.StatusEventInfoFromEvent(evt))
			},
			Failed: func(err error) {
				st := bridgev2.WrapErrorInStatus(err)
				c.SendMessageStatus(ctx, &st, bridgev2.StatusEventInfoFromEvent(evt))
			},
			Gone: func() {
				c.ended(evt.ID, false)
				_ = c.drop(ctx, string(evt.ID))
			},
		})
	}
	return c.Together(ctx, login, portal, items, reply)
}
