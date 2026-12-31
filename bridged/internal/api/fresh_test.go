package api

import (
	"context"
	"errors"
	"strconv"
	"sync/atomic"
	"testing"
	"time"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/networkid"
)

// the chat on show asks for its person once a day, however often the app says
// it is on show; what came is told to the app; a failure is tried again sooner
func TestFreshen(t *testing.T) {
	r := newRig(t, nil)
	room := r.roomOf("anna")
	var asked atomic.Int32
	fail := false
	r.n.freshAsk = func(ctx context.Context, l *bridgev2.UserLogin, p *bridgev2.Portal) error {
		asked.Add(1)
		if fail {
			return errors.New("no")
		}
		g, err := l.Bridge.GetGhostByID(ctx, networkid.UserID("anna"))
		if err != nil {
			return err
		}
		name := "Anna Nowa"
		g.UpdateInfo(ctx, &bridgev2.UserInfo{Name: &name})
		return nil
	}
	show := func() {
		for range 5 {
			r.must("session", map[string]any{"focused": true, "room": room})
		}
	}
	show()
	r.wait("the new name", func() bool {
		name, _ := r.n.Store.Profile(context.Background(), string(r.n.MX.GhostIntent("anna").GetMXID()))
		return name == "Anna Nowa"
	})
	if n := asked.Load(); n != 1 {
		t.Fatal("asked", n, "times")
	}
	// not in front: nothing
	key := freshKey + room
	_ = r.n.Store.Set(context.Background(), key, "0")
	r.must("session", map[string]any{"focused": false, "room": room})
	time.Sleep(50 * time.Millisecond)
	if n := asked.Load(); n != 1 {
		t.Fatal("asked with the app away")
	}
	fail = true
	show()
	r.wait("the next try", func() bool {
		next, _ := strconv.ParseInt(r.n.Store.Get(context.Background(), key), 10, 64)
		in := time.Until(time.Unix(next, 0))
		return asked.Load() == 2 && in > 0 && in <= freshAgain
	})
}
