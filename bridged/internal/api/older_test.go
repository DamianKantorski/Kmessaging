package api

import (
	"context"
	"encoding/json"
	"strings"
	"sync"
	"testing"
	"time"

	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/id"

	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

func (r *rig) roomOf(chat string) string {
	r.t.Helper()
	var room string
	r.wait("the chat of "+chat, func() bool {
		p, _ := r.n.Bridge.GetExistingPortalByKey(context.Background(), networkid.PortalKey{ID: networkid.PortalID(chat), Receiver: r.receiver()})
		if p == nil || p.MXID == "" {
			p, _ = r.n.Bridge.GetExistingPortalByKey(context.Background(), networkid.PortalKey{ID: networkid.PortalID(chat)})
		}
		if p != nil {
			room = string(p.MXID)
		}
		return room != ""
	})
	return room
}

func (r *rig) receiver() networkid.UserLoginID {
	for _, l := range r.n.User.GetUserLogins() {
		return l.ID
	}
	return ""
}

func (r *rig) count(room string) int {
	r.t.Helper()
	list, err := r.n.Store.History(context.Background(), room, 0, 0, 10000)
	if err != nil {
		r.t.Fatal(err)
	}
	return len(list)
}

// asked again and again, a chat's messages come to the very first: each once,
// in their order, and no further than that; also while the bridge fetches some
// of them by itself
func TestOlder(t *testing.T) {
	r := newRig(t, nil)
	room := r.roomOf("anna")
	first := r.count(room)
	ask := func() (more, pending bool) {
		res := r.must("older", map[string]any{"room": room})
		more, _ = res["more"].(bool)
		pending, _ = res["pending"].(bool)
		return
	}
	more, _ := ask()
	if n := r.count(room); !more || n <= first {
		t.Fatal("nothing older came:", first, "then", n)
	}
	for i := 0; more; i++ {
		if i > 40 {
			t.Fatal("no end to it")
		}
		more, _ = ask()
	}
	list, err := r.n.Store.History(context.Background(), room, 0, 0, 10000)
	if err != nil {
		t.Fatal(err)
	}
	seen, older, last := map[string]bool{}, 0, int64(1)<<62
	for _, e := range list {
		var c struct {
			Body string `json:"body"`
		}
		_ = json.Unmarshal(e.Content, &c)
		if e.TS > last {
			t.Fatal("out of order:", c.Body)
		}
		last = e.TS
		if strings.HasPrefix(c.Body, "Earlier message ") {
			older++
			if seen[c.Body] {
				t.Fatal("twice:", c.Body)
			}
			seen[c.Body] = true
		}
	}
	if older != demo.OlderMessages {
		t.Fatal("came:", older, "of", demo.OlderMessages)
	}
	// known from now on, nothing is asked of the network
	start := time.Now()
	if more, pending := ask(); more || pending || time.Since(start) > time.Second {
		t.Fatal("still more:", more, pending)
	}
	if r.n.Store.Get(context.Background(), olderKey+room) != olderNone {
		t.Fatal("the end is not remembered")
	}
}

func TestOlderAtOnce(t *testing.T) {
	r := newRig(t, nil)
	room := r.roomOf("anna")
	var wg sync.WaitGroup
	for range 5 {
		wg.Add(1)
		go func() {
			defer wg.Done()
			if _, err := r.do("older", map[string]any{"room": room}); err != nil {
				t.Error(err)
			}
		}()
	}
	wg.Wait()
	if !r.n.olderRuns.begin(id.RoomID(room)) {
		t.Fatal("one is still running")
	}
}

func TestOlderWithoutAny(t *testing.T) {
	r := newRig(t, nil)
	if res := r.must("older", map[string]any{"room": r.room}); res["more"] == true {
		t.Fatal("more in a chat that has no more")
	}
	if _, err := r.do("older", map[string]any{"room": "!nowhere:demo.kmessaging"}); err == nil {
		t.Fatal("no such chat, and no error")
	}
}
