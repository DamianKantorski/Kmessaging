package api

import (
	"context"
	"path/filepath"
	"testing"
	"time"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

// "send again" pressed twice, and on what has gone out: one message goes, once
func TestRetriedTwice(t *testing.T) {
	r := newRig(t, nil)
	evt := r.text("fail once, twice pressed")
	r.status(evt, "failed")
	first := r.must("retry", map[string]any{"events": []string{evt}})["count"]
	second := r.must("retry", map[string]any{"events": []string{evt, evt}})["count"]
	if first != float64(1) || second != float64(0) {
		t.Errorf("sent again %v and %v times", first, second)
	}
	r.status(evt, "sent")
	if n := r.must("retry", map[string]any{"events": []string{evt, "$none"}})["count"]; n != float64(0) {
		t.Errorf("a sent one sent again: %v", n)
	}
}

// the same one cancelled twice, and the network's answer after it
func TestCancelledTwice(t *testing.T) {
	r := newRig(t, nil)
	slow := r.text("slow, taken back twice")
	r.wait("it to be on its way", func() bool { return r.n.MX.OnItsWay(slow) })
	for range 2 {
		if res := r.must("cancel", map[string]any{"event": slow}); res["later"] != true {
			t.Errorf("on its way: %v", res)
		}
	}
	// it arrives all the same, and is undone then
	r.wait("it undone", func() bool { e := r.event(slow); return e == nil || e.Redacted })
	if _, err := r.do("retry", map[string]any{"events": []string{slow}}); err != nil {
		t.Error(err)
	}
	if e := r.event(slow); e != nil && e.Status == "sending" {
		t.Error("it is being sent again")
	}
}

// a message deleted for all can't be changed any more
func TestEditOfADeletedOne(t *testing.T) {
	r := newRig(t, nil)
	evt := r.text("to be deleted")
	r.status(evt, "sent")
	r.must("edit", map[string]any{"room": r.room, "event": evt, "text": "better"})
	r.wait("the edit", func() bool { return len(r.event(evt).Edited) > 0 })
	r.must("redact", map[string]any{"room": r.room, "event": evt})
	r.wait("the deletion", func() bool { return r.event(evt).Redacted })
	if _, err := r.do("edit", map[string]any{"room": r.room, "event": evt, "text": "back again"}); err == nil {
		t.Error("it was edited")
	}
	time.Sleep(300 * time.Millisecond)
	if e := r.event(evt); !e.Redacted || len(e.Edited) > 0 || string(e.Content) != "{}" {
		t.Errorf("the deleted one: %s / %s", e.Content, e.Edited)
	}
}

// the app is closed while messages go out, and opened again: the one under way
// says that it failed, nothing is sent by itself, and nothing is there twice
func TestClosedWhileSending(t *testing.T) {
	if raceDetector {
		t.Skip("mautrix has a race of its own here")
	}
	data := t.TempDir()
	start := func() *rig {
		ctx, cancel := context.WithCancel(context.Background())
		srv := &Server{Networks: map[string]*Network{}, Log: zerolog.Nop()}
		n := &Network{Name: "demo", Display: "Demo", Conn: &demo.Connector{}}
		srv.Networks["demo"], srv.Order = n, []string{"demo"}
		if err := n.Start(ctx, data, srv, zerolog.Nop()); err != nil {
			t.Fatal(err)
		}
		return &rig{t: t, srv: srv, n: n, stop: func() { cancel(); n.Stop() }}
	}
	r := start()
	p := r.must("login_start", map[string]any{"flow": "name"})["process"]
	r.must("login_submit", map[string]any{"process": p, "input": map[string]string{"name": "Alex", "style": "Classic"}})
	r.must("login_submit", map[string]any{"process": p, "input": map[string]string{"pin": ""}})
	r.wait("a chat", func() bool {
		rooms, _ := r.n.Store.Rooms(context.Background())
		if len(rooms) > 0 {
			r.room = rooms[0].ID
		}
		return len(rooms) >= 3
	})
	done := r.text("gone out")
	r.status(done, "sent")
	slow, next := r.text("slow one"), r.text("behind it")
	r.wait("it to be on its way", func() bool { return r.n.MX.OnItsWay(slow) })
	before, _ := r.n.Store.Rooms(context.Background())
	r.stop()

	room := r.room
	r = start()
	defer r.stop()
	r.room = room
	for evt, want := range map[string]string{done: "sent", slow: "failed", next: "failed"} {
		if e := r.event(evt); e == nil || e.Status != want {
			t.Errorf("%s: %+v, want %s", evt, e, want)
		}
	}
	if after, _ := r.n.Store.Rooms(context.Background()); len(after) != len(before) {
		t.Errorf("%d chats, %d before", len(after), len(before))
	}
	// by hand it goes, once
	if n := r.must("retry", map[string]any{"events": []string{next}})["count"]; n != float64(1) {
		t.Errorf("sent again: %v", n)
	}
	r.status(next, "sent")
}

// a network whose database is damaged does not start, says so, and leaves the
// file alone; the others do
func TestDamagedDatabase(t *testing.T) {
	data := t.TempDir()
	srv := &Server{Networks: map[string]*Network{}, Log: zerolog.Nop()}
	for _, name := range []string{"bad", "good"} {
		srv.Networks[name] = &Network{Name: name, Display: name, Conn: &demo.Connector{}}
		srv.Order = append(srv.Order, name)
	}
	junk := writeJunk(t, filepath.Join(data, "bad"), "bridge.db")
	for _, name := range srv.Order {
		_ = srv.Networks[name].Start(context.Background(), data, srv, zerolog.Nop())
	}
	defer srv.Networks["good"].Stop()
	if srv.Networks["bad"].Failed == "" || srv.Networks["good"].Failed != "" {
		t.Fatalf("bad: %q, good: %q", srv.Networks["bad"].Failed, srv.Networks["good"].Failed)
	}
	if !junk() {
		t.Error("the damaged file was changed")
	}
	if _, err := srv.dispatch(context.Background(), "chats", []byte(`{"network":"good"}`)); err != nil {
		t.Error(err)
	}
	if _, err := srv.dispatch(context.Background(), "chats", []byte(`{"network":"bad"}`)); err == nil {
		t.Error("the bad one has chats")
	}
}

// what somebody else wrote is theirs to change, on this screen too
func TestEditOfSomebodyElses(t *testing.T) {
	r := newRig(t, nil)
	page := r.must("history", map[string]any{"room": r.room, "limit": 50})
	tried := 0
	for _, v := range page["events"].([]any) {
		e := v.(map[string]any)
		if e["from_me"] == true || e["redacted"] == true {
			continue
		}
		tried++
		evt := e["id"].(string)
		if _, err := r.do("edit", map[string]any{"room": r.room, "event": evt, "text": "I never said that"}); err == nil {
			t.Error("it was edited")
		}
		if len(r.event(evt).Edited) > 0 {
			t.Error("it is shown as edited")
		}
	}
	if tried == 0 {
		t.Skip("nobody else wrote here")
	}
}
