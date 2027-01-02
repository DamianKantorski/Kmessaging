package store

import (
	"bytes"
	"context"
	"database/sql"
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
)

func open(t *testing.T, path string) *Store {
	t.Helper()
	s, err := Open(path)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { s.Close() })
	return s
}

// a database as 0.2 made it: without the starred table and the blocked column
func oldStore(t *testing.T) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), "store.db")
	db, err := sql.Open("sqlite3", "file:"+path+"?_journal_mode=WAL")
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	old, _, ok := strings.Cut(schema, "-- messages the user starred")
	if !ok || strings.Contains(old, "blocked") {
		t.Fatal("the schema is not what this test makes an old one of")
	}
	for _, q := range []string{old,
		`INSERT INTO room (id, name, is_dm, dm_user, last_ts, read_upto, unread, muted_until, tags) VALUES ('!r', 'Anna', 1, '@anna', 30, 10, 2, -1, 'm.favourite')`,
		`INSERT INTO event (id, room_id, sender, ts, type, content) VALUES ('$1', '!r', '@anna', 10, 'm.room.message', '{"body":"one"}')`,
		`INSERT INTO event (id, room_id, sender, ts, type, content) VALUES ('$2', '!r', '@anna', 20, 'm.room.message', '{"body":"two"}')`,
		`INSERT INTO event (id, room_id, sender, ts, type, content) VALUES ('$3', '!r', '@anna', 30, 'm.room.message', '{"body":"żółw 🐢"}')`,
		`INSERT INTO media (uri, path, name) VALUES ('mxc://a', '/x/a.jpg', 'a.jpg')`,
		`INSERT INTO profile (user_id, name) VALUES ('@anna', 'Anna')`,
		`INSERT INTO kv (key, value) VALUES ('albums_marked', '1')`} {
		if _, err = db.Exec(q); err != nil {
			t.Fatal(err)
		}
	}
	return path
}

func check(t *testing.T, s *Store) {
	t.Helper()
	ctx := context.Background()
	r, err := s.Room(ctx, "!r")
	if err != nil || r == nil {
		t.Fatalf("the room: %v, %v", r, err)
	}
	if r.Name != "Anna" || !r.IsDM || r.Unread != 2 || r.ReadUpto != 10 || r.MutedUntil != -1 || r.Tags != "m.favourite" || r.Blocked {
		t.Errorf("the room: %+v", r)
	}
	h, err := s.History(ctx, "!r", 0, 0, 10)
	if err != nil || len(h) != 3 || h[0].ID != "$3" || h[2].ID != "$1" || !strings.Contains(string(h[0].Content), "żółw 🐢") {
		t.Errorf("the history: %v, %v", h, err)
	}
	if m, _ := s.Media(ctx, "mxc://a"); m == nil || m.Path != "/x/a.jpg" {
		t.Errorf("the media: %+v", m)
	}
	if name, _ := s.Profile(ctx, "@anna"); name != "Anna" || s.Get(ctx, "albums_marked") != "1" {
		t.Error("the profile or the notes")
	}
}

// an old one is brought up to date with all that is in it, and opened again
// and again there is nothing left to do
func TestOldStoreIsBroughtUpToDate(t *testing.T) {
	path := oldStore(t)
	ctx := context.Background()
	for range 3 {
		s, err := Open(path)
		if err != nil {
			t.Fatal(err)
		}
		check(t, s)
		if err = s.SetStarred(ctx, "$2", true); err != nil || !s.Starred(ctx, "$2") {
			t.Errorf("the star: %v", err)
		}
		if err = s.SetBlocked(ctx, nil); err != nil {
			t.Error(err)
		}
		s.Close()
	}
}

// both at once: one of them changes it, neither fails
func TestOldStoreOpenedTwiceAtOnce(t *testing.T) {
	for range 10 {
		path := oldStore(t)
		var wg sync.WaitGroup
		for range 4 {
			wg.Go(func() {
				s, err := Open(path)
				if err != nil {
					t.Error(err)
					return
				}
				defer s.Close()
				if r, err := s.Room(context.Background(), "!r"); err != nil || r == nil {
					t.Errorf("%v, %v", r, err)
				}
			})
		}
		wg.Wait()
	}
}

// what a newer app added is not ours to know, and no harm to an older one
func TestStoreOfANewerApp(t *testing.T) {
	path := oldStore(t)
	s := open(t, path)
	for _, q := range []string{`ALTER TABLE room ADD COLUMN later TEXT NOT NULL DEFAULT 'x'`, `ALTER TABLE event ADD COLUMN later INTEGER NOT NULL DEFAULT 7`, `CREATE TABLE later (a)`} {
		if _, err := s.db.Exec(q); err != nil {
			t.Fatal(err)
		}
	}
	s.Close()
	s = open(t, path)
	check(t, s)
	if ok, err := s.AddEvent(context.Background(), &Event{ID: "$4", RoomID: "!r", Sender: "@anna", TS: 40, Type: "m.room.message", Content: json.RawMessage(`{}`)}, "@me"); err != nil || !ok {
		t.Errorf("a new message: %v, %v", ok, err)
	}
}

// damaged: an error, and the file stays as it was for whoever can save it
func TestDamagedStore(t *testing.T) {
	path := oldStore(t)
	open(t, path).Close()
	whole, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	for name, data := range map[string][]byte{
		"no database": []byte(strings.Repeat("this is no database at all. ", 300)),
		"header":      append([]byte("SQLite format 4\x00"), whole[16:]...),
		"schema":      append(bytes.Clone(whole[:100]), bytes.Repeat([]byte{0xff}, len(whole)-100)...),
		"cut":         whole[:4096+100],
	} {
		t.Run(name, func(t *testing.T) {
			file := filepath.Join(t.TempDir(), "store.db")
			if err := os.WriteFile(file, data, 0o600); err != nil {
				t.Fatal(err)
			}
			s, err := Open(file)
			if err == nil {
				// (a page lost further in shows when it is read)
				_, err = s.History(context.Background(), "!r", 0, 0, 10)
				s.Close()
			}
			if err == nil {
				t.Error("nothing was wrong with it")
			}
			if now, _ := os.ReadFile(file); !bytes.Equal(now, data) {
				t.Error("the file was changed")
			}
		})
	}
	// an empty file is a new database (one made and not yet written)
	empty := filepath.Join(t.TempDir(), "store.db")
	if err := os.WriteFile(empty, nil, 0o600); err != nil {
		t.Fatal(err)
	}
	if rooms, err := open(t, empty).Rooms(context.Background()); err != nil || len(rooms) != 0 {
		t.Errorf("%v, %v", rooms, err)
	}
}

// the disk is full: what does not fit is an error, what was there stays, and
// with room again it goes on
func TestFullDisk(t *testing.T) {
	ctx := context.Background()
	s := open(t, oldStore(t))
	var pages int
	if err := s.db.QueryRow(`PRAGMA page_count`).Scan(&pages); err != nil {
		t.Fatal(err)
	}
	limit := func(n int) {
		if _, err := s.db.Exec(fmt.Sprintf(`PRAGMA max_page_count = %d`, n)); err != nil {
			t.Fatal(err)
		}
	}
	big := &Event{ID: "$big", RoomID: "!r", Sender: "@anna", TS: 99, Type: "m.room.message",
		Content: json.RawMessage(`{"body":"` + strings.Repeat("x", 200_000) + `"}`)}
	limit(pages)
	if ok, err := s.AddEvent(ctx, big, "@me"); err == nil || ok {
		t.Fatalf("it fitted: %v, %v", ok, err)
	}
	check(t, s) // (the count of unread ones and the time of the last, too)
	if r, _ := s.Room(ctx, "!r"); r.LastTS != 30 {
		t.Errorf("last message at %d", r.LastTS)
	}
	limit(1 << 20)
	if ok, err := s.AddEvent(ctx, big, "@me"); err != nil || !ok {
		t.Errorf("with room again: %v, %v", ok, err)
	}
}

// many at once, readers too: nothing lost, and the counts are right
func TestManyAtOnce(t *testing.T) {
	ctx := context.Background()
	s := open(t, oldStore(t))
	const writers, each = 8, 25
	var wg sync.WaitGroup
	for w := range writers {
		wg.Go(func() {
			for i := range each {
				// (each one twice, as a sync brings what came live)
				e := &Event{ID: fmt.Sprintf("$%d-%d", w, i), RoomID: "!r", Sender: "@anna", TS: int64(1000 + i), Type: "m.room.message", Content: json.RawMessage(`{}`)}
				for range 2 {
					if _, err := s.AddEvent(ctx, e, "@me"); err != nil {
						t.Error(err)
					}
				}
			}
		})
		wg.Go(func() {
			for range each {
				if _, err := s.History(ctx, "!r", 0, 0, 20); err != nil {
					t.Error(err)
				}
			}
		})
	}
	wg.Wait()
	if r, err := s.Room(ctx, "!r"); err != nil || r.Unread != 2+writers*each {
		t.Errorf("%+v, %v", r, err)
	}
}
