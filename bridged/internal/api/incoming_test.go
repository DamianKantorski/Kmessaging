package api

import (
	"context"
	"testing"
	"time"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/bridgev2/simplevent"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"
)

// Closed while a file of one message is still being fetched: neither that one
// nor the next is told to the network as arrived, so both come again.
func TestClosedWhileMessagesCome(t *testing.T) {
	r := newRig(t, nil)
	login := r.n.User.GetUserLogins()[0]
	portal, err := r.n.Bridge.GetPortalByMXID(context.Background(), id.RoomID(r.room))
	if err != nil || portal == nil {
		t.Fatal(portal, err)
	}
	notice := &bridgev2.ConvertedMessage{Parts: []*bridgev2.ConvertedMessagePart{{Type: event.EventMessage,
		Content: &event.MessageEventContent{MsgType: event.MsgNotice, Body: "came-in-the-end"}}}}
	started := make(chan struct{})
	come := func(msg string, convert func(ctx context.Context)) chan bridgev2.EventHandlingResult {
		done := make(chan bridgev2.EventHandlingResult, 1)
		go func() {
			done <- login.QueueRemoteEvent(&simplevent.Message[string]{
				EventMeta: simplevent.EventMeta{Type: bridgev2.RemoteEventMessage, PortalKey: portal.PortalKey,
					Sender: bridgev2.EventSender{Sender: "anna"}, Timestamp: time.Now()},
				ID: networkid.MessageID(msg),
				ConvertMessageFunc: func(ctx context.Context, _ *bridgev2.Portal, _ bridgev2.MatrixAPI, _ string) (*bridgev2.ConvertedMessage, error) {
					convert(ctx)
					return notice, nil
				},
			})
		}()
		return done
	}

	// handled: it is in the store by the time the network is told
	if res := <-come("quick", func(context.Context) {}); !res.Success || res.Queued {
		t.Fatalf("a plain message: %+v", res)
	}
	if part, err := r.n.Bridge.DB.Message.GetFirstPartByID(context.Background(), portal.Receiver, "quick"); err != nil || part == nil {
		t.Fatalf("not known to the bridge: %v, %v", part, err)
	} else if r.event(string(part.MXID)) == nil {
		t.Fatal("not in the store")
	}

	// (WhatsApp's own way with a download cut short: a notice in its place)
	slow := come("slow", func(ctx context.Context) { close(started); <-ctx.Done() })
	<-started
	behind := come("behind", func(context.Context) {})
	select {
	case res := <-behind:
		t.Fatalf("told as arrived while still waiting: %+v", res)
	case <-time.After(300 * time.Millisecond):
	}
	r.stop()
	for name, c := range map[string]chan bridgev2.EventHandlingResult{"slow": slow, "behind": behind} {
		select {
		case res := <-c:
			if res.Success {
				t.Errorf("%s was told as arrived: %+v", name, res)
			}
		case <-time.After(10 * time.Second):
			t.Errorf("%s: no answer", name)
		}
	}
}
