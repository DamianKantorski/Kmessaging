package store

import (
	"context"
	"encoding/json"
	"fmt"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func chat(t *testing.T) *Store {
	t.Helper()
	s := open(t, filepath.Join(t.TempDir(), "store.db"))
	if err := s.CreateRoom(context.Background(), &Room{ID: "!r"}); err != nil {
		t.Fatal(err)
	}
	return s
}

func add(t *testing.T, s *Store, id string, ts int64, rel ...string) {
	t.Helper()
	e := &Event{ID: id, RoomID: "!r", Sender: "@anna", TS: ts, Type: "m.room.message", Content: json.RawMessage(`{"body":"body of ` + id + `"}`)}
	if len(rel) == 2 {
		e.RelType, e.Relates = rel[0], rel[1]
	}
	if _, err := s.AddEvent(context.Background(), e, "@me"); err != nil {
		t.Fatal(err)
	}
}

// pages of every size give each message once, newest first, also where many
// are of one millisecond and came in any order; edits are no messages
func TestHistoryPages(t *testing.T) {
	ctx := context.Background()
	s := chat(t)
	var want []string
	for i, ts := range []int64{50, 10, 30, 30, 30, 30, 20, 40, 30, 10} {
		add(t, s, fmt.Sprintf("$%d", i), ts)
	}
	for _, i := range []int{0, 7, 8, 5, 4, 3, 2, 6, 9, 1} {
		want = append(want, fmt.Sprintf("$%d", i))
	}
	add(t, s, "$edit", 60, "m.replace", "$1")
	for size := 1; size <= 11; size++ {
		var got []string
		var ts, seq int64
		for {
			page, err := s.History(ctx, "!r", ts, seq, size)
			if err != nil {
				t.Fatal(err)
			}
			for _, e := range page {
				got = append(got, e.ID)
				ts, seq = e.TS, e.Seq
			}
			if len(page) < size {
				break
			}
			// one comes in the middle of it: the older pages don't shift
			if size == 3 && len(got) == 3 {
				add(t, s, "$new", 70)
				defer func() { _, _ = s.DeleteEvent(ctx, "$new", "@me") }()
			}
		}
		if !slices.Equal(got, want) {
			t.Errorf("pages of %d: %v, want %v", size, got, want)
		}
		_, _ = s.DeleteEvent(ctx, "$new", "@me")
	}
}

// deleted for all: nothing of what it said is left in the database, not in
// its edits either, and an edit that comes afterwards does not bring it back
func TestDeletedSaysNothing(t *testing.T) {
	ctx := context.Background()
	s := chat(t)
	add(t, s, "$secret", 10)
	add(t, s, "$secret-edit", 20, "m.replace", "$secret")
	if err := s.SetEdited(ctx, "$secret", json.RawMessage(`{"body":"secret again"}`)); err != nil {
		t.Fatal(err)
	}
	if _, err := s.SetRedacted(ctx, "$secret", "@me"); err != nil {
		t.Fatal(err)
	}
	if err := s.SetEdited(ctx, "$secret", json.RawMessage(`{"body":"secret later"}`)); err != nil {
		t.Fatal(err)
	}
	add(t, s, "$secret-edit2", 30, "m.replace", "$secret")
	if err := s.SetEdited(ctx, "$secret", json.RawMessage(`{"body":"secret later still"}`)); err != nil {
		t.Fatal(err)
	}
	rows, err := s.db.Query(`SELECT id, content || edited FROM event`)
	if err != nil {
		t.Fatal(err)
	}
	defer rows.Close()
	for rows.Next() {
		var id, all string
		if err := rows.Scan(&id, &all); err != nil {
			t.Fatal(err)
		}
		if strings.Contains(all, "secret") {
			t.Errorf("%s still says %s", id, all)
		}
	}
	// twice is as once
	if e, err := s.SetRedacted(ctx, "$secret", "@me"); err != nil || e == nil || !e.Redacted {
		t.Errorf("%+v, %v", e, err)
	}
	if e, err := s.SetRedacted(ctx, "$none", "@me"); err != nil || e != nil {
		t.Errorf("%+v, %v", e, err)
	}
}
