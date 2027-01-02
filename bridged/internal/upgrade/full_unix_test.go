//go:build unix

package upgrade

import (
	"database/sql"
	"fmt"
	"os"
	"os/signal"
	"path/filepath"
	"strings"
	"syscall"
	"testing"
)

// noLargerThan: no file of this process may grow beyond that, as on a full
// disk ("file too large" in place of "no space left", the same to the code)
func noLargerThan(t *testing.T, bytes uint64) (lift func()) {
	t.Helper()
	signal.Ignore(syscall.SIGXFSZ)
	var old syscall.Rlimit
	if err := syscall.Getrlimit(syscall.RLIMIT_FSIZE, &old); err != nil {
		t.Skip(err)
	}
	if err := syscall.Setrlimit(syscall.RLIMIT_FSIZE, &syscall.Rlimit{Cur: bytes, Max: old.Max}); err != nil {
		t.Skip(err)
	}
	lift = func() { _ = syscall.Setrlimit(syscall.RLIMIT_FSIZE, &old) }
	t.Cleanup(lift)
	return lift
}

func database(t *testing.T, dir string, rows int) {
	t.Helper()
	db, err := sql.Open("sqlite3", "file:"+filepath.Join(dir, "bridge.db")+"?_journal_mode=WAL")
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	if _, err = db.Exec(`CREATE TABLE m (id INTEGER PRIMARY KEY, body TEXT)`); err != nil {
		t.Fatal(err)
	}
	for i := range rows {
		if _, err = db.Exec(`INSERT INTO m (body) VALUES (?)`, fmt.Sprint(i, strings.Repeat("x", 2000))); err != nil {
			t.Fatal(err)
		}
	}
}

func count(t *testing.T, dir string) (n int) {
	t.Helper()
	db, err := sql.Open("sqlite3", "file:"+filepath.Join(dir, "bridge.db")+"?mode=ro")
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	if err = db.QueryRow(`SELECT COUNT(*) FROM m`).Scan(&n); err != nil {
		t.Fatal(err)
	}
	return n
}

// no room for the copy: no update, the database is as it was, no half of a
// copy stays (it would be put back), and with room again it goes
func TestNoRoomForTheCopy(t *testing.T) {
	dir := t.TempDir()
	database(t, dir, 300)
	lift := noLargerThan(t, 100_000)
	if _, err := Before(dir, "new"); err == nil {
		t.Fatal("it was copied")
	}
	lift()
	if _, err := os.Stat(filepath.Join(dir, "before-update")); err == nil {
		t.Error("half of a copy is left")
	}
	if n := count(t, dir); n != 300 {
		t.Errorf("%d rows", n)
	}
	g, err := Before(dir, "new")
	if err != nil {
		t.Fatal(err)
	}
	if err = g.Done(); err != nil {
		t.Fatal(err)
	}
}

// no room while the copy is put back: it says so, and stays to be tried again
func TestNoRoomToPutItBack(t *testing.T) {
	dir := t.TempDir()
	database(t, dir, 300)
	g, err := Before(dir, "new")
	if err != nil {
		t.Fatal(err)
	}
	// (the change that fails)
	db, _ := sql.Open("sqlite3", "file:"+filepath.Join(dir, "bridge.db"))
	if _, err = db.Exec(`DELETE FROM m WHERE id > 5`); err != nil {
		t.Fatal(err)
	}
	db.Close()
	lift := noLargerThan(t, 100_000)
	if err = g.Failed(); err == nil {
		t.Fatal("it was put back")
	}
	lift()
	// the next start
	if _, err = Before(dir, "new"); err != nil {
		t.Fatal(err)
	}
	if n := count(t, dir); n != 300 {
		t.Errorf("%d rows after the next start", n)
	}
}
