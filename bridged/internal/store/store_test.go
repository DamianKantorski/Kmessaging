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
