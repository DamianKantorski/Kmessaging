package api

import (
	"context"
	"database/sql"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

// a database a newer version changed: that network stays off and untouched,
// the daemon and the others go on
func TestNewerDatabaseIsLeftAlone(t *testing.T) {
	ctx := context.Background()
	data := t.TempDir()
	srv := &Server{Networks: map[string]*Network{}, Log: zerolog.Nop()}
	start := func() *Network {
		n := &Network{Name: "demo", Display: "Demo", Conn: &demo.Connector{}}
		srv.Networks["demo"], srv.Order = n, []string{"demo"}
		_ = n.Start(ctx, data, srv, zerolog.Nop())
		return n
	}
	n := start()
	if n.Failed != "" {
		t.Fatal(n.Failed)
	}
	n.Stop()

	file := filepath.Join(data, "demo", "bridge.db")
	db, err := sql.Open("sqlite3", "file:"+file)
	if err != nil {
		t.Fatal(err)
	}
	if _, err = db.Exec(`UPDATE version SET version = 9999, compat = 9999`); err != nil {
		t.Fatal(err)
	}
	db.Close()
	// (this older app's libraries are not the ones that had it last)
	if err = os.WriteFile(filepath.Join(data, "demo", "libraries"), []byte("newer"), 0o600); err != nil {
		t.Fatal(err)
	}

	n = start()
	if !n.FailedNewer {
		t.Fatalf("not refused as newer: %q", n.Failed)
	}
	if _, err = srv.network("demo"); err == nil || !strings.Contains(err.Error(), "did not start") {
		t.Fatalf("network() = %v", err)
	}
	info := srv.hello().(map[string]any)["networks"].([]networkInfo)[0]
	if !info.FailedNewer || info.Failed == "" {
		t.Fatalf("hello says %+v", info)
	}
	if _, err = srv.session(ctx, []byte(`{"focused":true}`)); err != nil {
		t.Fatal(err)
	}
	n.Stop()

	var v int
	if db, err = sql.Open("sqlite3", "file:"+file); err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	if err = db.QueryRow(`SELECT version FROM version`).Scan(&v); err != nil || v != 9999 {
		t.Fatalf("version = %d, %v", v, err)
	}
}
