package store

import (
	"context"
	"encoding/json"
	"path/filepath"
	"testing"
)

func TestEventAccountingAndReadTransactions(t *testing.T) {
	ctx := context.Background()
	s, err := Open(filepath.Join(t.TempDir(), "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	if err := s.CreateRoom(ctx, &Room{ID: "!room:test", Name: "test"}); err != nil {
		t.Fatal(err)
	}

	e := &Event{ID: "$event", RoomID: "!room:test", Sender: "@other:test", TS: 100,
		Type: "m.room.message", Content: json.RawMessage(`{"body":"hello"}`)}
	inserted, err := s.AddEvent(ctx, e, "@me:test")
	if err != nil || !inserted {
		t.Fatalf("AddEvent = %v, %v", inserted, err)
	}
	room, err := s.Room(ctx, e.RoomID)
	if err != nil {
		t.Fatal(err)
	}
	if room.Unread != 1 || room.LastTS != 100 {
		t.Fatalf("unexpected room counters: unread=%d last_ts=%d", room.Unread, room.LastTS)
	}

	if err := s.MarkRead(ctx, e.RoomID, 100, "@me:test"); err != nil {
		t.Fatal(err)
	}
	room, err = s.Room(ctx, e.RoomID)
	if err != nil {
		t.Fatal(err)
	}
	if room.Unread != 0 || room.ReadUpto != 100 {
		t.Fatalf("MarkRead did not update counters: %+v", room)
	}
}

func TestDuplicateEventIsIgnored(t *testing.T) {
	ctx := context.Background()
	s, err := Open(filepath.Join(t.TempDir(), "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	if err := s.CreateRoom(ctx, &Room{ID: "!room:test"}); err != nil {
		t.Fatal(err)
	}
	e := &Event{ID: "$same", RoomID: "!room:test", Sender: "@a:test", TS: 1,
		Type: "m.room.message", Content: json.RawMessage(`{}`)}
	if ok, err := s.AddEvent(ctx, e, "@me:test"); err != nil || !ok {
		t.Fatalf("first insert: %v, %v", ok, err)
	}
	if ok, err := s.AddEvent(ctx, e, "@me:test"); err != nil || ok {
		t.Fatalf("duplicate insert: %v, %v", ok, err)
	}
}

func TestStarAndDeleteForMe(t *testing.T) {
	ctx := context.Background()
	s, err := Open(filepath.Join(t.TempDir(), "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	if err := s.CreateRoom(ctx, &Room{ID: "!room:test"}); err != nil {
		t.Fatal(err)
	}
	msg := &Event{ID: "$msg", RoomID: "!room:test", Sender: "@other:test", TS: 100,
		Type: "m.room.message", Content: json.RawMessage(`{"body":"hello"}`)}
	react := &Event{ID: "$react", RoomID: "!room:test", Sender: "@other:test", TS: 101,
		Type: "m.reaction", Content: json.RawMessage(`{}`), Relates: "$msg", RelType: "m.annotation"}
	for _, e := range []*Event{msg, react} {
		if _, err := s.AddEvent(ctx, e, "@me:test"); err != nil {
			t.Fatal(err)
		}
	}
	if err := s.SetStarred(ctx, "$msg", true); err != nil || !s.Starred(ctx, "$msg") {
		t.Fatalf("SetStarred: %v", err)
	}
	gone, err := s.DeleteEvent(ctx, "$msg", "@me:test")
	if err != nil || gone == nil {
		t.Fatalf("DeleteEvent = %v, %v", gone, err)
	}
	for _, id := range []string{"$msg", "$react"} {
		if e, _ := s.Event(ctx, id); e != nil {
			t.Fatalf("%s still there", id)
		}
	}
	if s.Starred(ctx, "$msg") {
		t.Fatal("star outlived the message")
	}
	if room, _ := s.Room(ctx, "!room:test"); room.Unread != 0 {
		t.Fatalf("unread %d after the only message went", room.Unread)
	}
}

func TestRequeue(t *testing.T) {
	ctx := context.Background()
	s, err := Open(filepath.Join(t.TempDir(), "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	const room, me = "!room:test", "@me:test"
	if err := s.CreateRoom(ctx, &Room{ID: room}); err != nil {
		t.Fatal(err)
	}
	for i, id := range []string{"$sent", "$failed", "$sending"} {
		if _, err := s.AddEvent(ctx, &Event{ID: id, RoomID: room, Sender: me, TS: int64(100 + i),
			Type: "m.room.message", Content: json.RawMessage(`{"body":"x"}`)}, me); err != nil {
			t.Fatal(err)
		}
		if err := s.SetStatus(ctx, id, id[1:], "why"); err != nil {
			t.Fatal(err)
		}
	}
	// only what did not go out, and once
	for _, id := range []string{"$sent", "$sending", "$none"} {
		if e, err := s.Requeue(ctx, id, 500); err != nil || e != nil {
			t.Fatalf("Requeue(%s) = %v, %v", id, e, err)
		}
	}
	e, err := s.Requeue(ctx, "$failed", 500)
	if err != nil || e == nil || e.TS != 500 || e.Status != "sending" || e.Error != "" {
		t.Fatalf("Requeue = %+v, %v", e, err)
	}
	if e, _ := s.Requeue(ctx, "$failed", 600); e != nil {
		t.Fatal("taken twice")
	}
	if r, _ := s.Room(ctx, room); r.LastTS != 500 {
		t.Fatalf("last_ts = %d", r.LastTS)
	}
	// the daemon stopped with two on their way
	if n, err := s.FailInterrupted(ctx, "interrupted"); err != nil || n != 2 {
		t.Fatalf("FailInterrupted = %d, %v", n, err)
	}
	if e, _ := s.Event(ctx, "$sent"); e.Status != "sent" {
		t.Fatalf("a sent one is %q", e.Status)
	}
}

func TestLastKept(t *testing.T) {
	ctx := context.Background()
	s, err := Open(filepath.Join(t.TempDir(), "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	if err := s.CreateRoom(ctx, &Room{ID: "!room:test"}); err != nil {
		t.Fatal(err)
	}
	for i, id := range []string{"$a", "$b", "$c"} {
		if _, err := s.AddEvent(ctx, &Event{ID: id, RoomID: "!room:test", Sender: "@other:test", TS: int64(100 + i),
			Type: "m.room.message", Content: json.RawMessage(`{"body":"hello"}`)}, "@me:test"); err != nil {
			t.Fatal(err)
		}
	}
	for _, step := range []struct{ redact, want string }{{"", "$c"}, {"$c", "$b"}, {"$b", "$a"}, {"$a", ""}} {
		if step.redact != "" {
			if _, err := s.SetRedacted(ctx, step.redact, "@me:test"); err != nil {
				t.Fatal(err)
			}
		}
		e, err := s.LastKept(ctx, "!room:test")
		if err != nil {
			t.Fatal(err)
		}
		got := ""
		if e != nil {
			got = e.ID
		}
		if got != step.want {
			t.Errorf("after %q: %q, not %q", step.redact, got, step.want)
		}
		if last, _ := s.LastMessage(ctx, "!room:test"); last == nil || last.ID != "$c" {
			t.Errorf("the last message is %v", last)
		}
	}
}
