package upgrade

import (
	"context"
	"database/sql"
	"path/filepath"
	"testing"
	"time"

	_ "github.com/mattn/go-sqlite3"
)

// a connection in use when its database was closed ends a moment later: then
// SQLite moves the -wal file's changes into the database and deletes it. In
// the middle of copying the two, the copy must still have those changes
func TestCopyWhileAConnectionEnds(t *testing.T) {
	ctx := context.Background()
	for i := range 60 {
		dir := t.TempDir()
		file := "file:" + filepath.Join(dir, "bridge.db") + "?_journal_mode=WAL&_busy_timeout=5000"
		old, err := sql.Open("sqlite3", file)
		if err != nil {
			t.Fatal(err)
		}
		// (big enough for copying it to take a while)
		if _, err = old.Exec(`CREATE TABLE version (v INTEGER); INSERT INTO version VALUES (36);
			CREATE TABLE filler (b BLOB); INSERT INTO filler VALUES (zeroblob(3000000)); PRAGMA wal_checkpoint(TRUNCATE)`); err != nil {
			t.Fatal(err)
		}
		busy, err := old.Conn(ctx)
		if err != nil {
			t.Fatal(err)
		}
		if err = busy.PingContext(ctx); err != nil {
			t.Fatal(err)
		}
		if _, err = busy.ExecContext(ctx, `UPDATE version SET v = 9999`); err != nil {
			t.Fatal(err)
		}
		ended := make(chan struct{})
		go func() {
			time.Sleep(time.Duration(i) * 100 * time.Microsecond)
			busy.Close()
			old.Close()
			close(ended)
		}()
		g, err := Before(dir, "new")
		if err != nil {
			t.Fatal(err)
		}
		<-ended
		if err = g.Failed(); err != nil {
			t.Fatal(err)
		}

		db, err := sql.Open("sqlite3", file)
		if err != nil {
			t.Fatal(err)
		}
		var v int
		err = db.QueryRow(`SELECT v FROM version`).Scan(&v)
		db.Close()
		if err != nil || v != 9999 {
			t.Fatalf("round %d: version = %d, %v", i, v, err)
		}
	}
}
