// Package upgrade keeps a network's databases whole when newer bridge
// libraries change them: they are copied first, and put back when the change
// fails or is cut short.
//
// Only until the bridge connects. After that a copy must never come back:
// WhatsApp's holds encryption state that moves with every message, and an old
// one makes messages unreadable. So the copy goes before the logins start.
package upgrade

import (
	"context"
	"database/sql"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"runtime/debug"
	"strings"

	"github.com/mattn/go-sqlite3"
)

// the libraries whose versions make a database new
var libraries = []string{
	"go.mau.fi/mautrix-meta",
	"go.mau.fi/mautrix-signal",
	"go.mau.fi/mautrix-whatsapp",
	"go.mau.fi/util",
	"go.mau.fi/whatsmeow",
	"maunium.net/go/mautrix",
}

// Libraries: their versions, as built in
func Libraries() string {
	info, ok := debug.ReadBuildInfo()
	if !ok {
		return ""
	}
	var out []string
	for _, dep := range info.Deps {
		for _, l := range libraries {
			if dep.Path == l {
				out = append(out, l+" "+dep.Version)
			}
		}
	}
	return strings.Join(out, "\n") + "\n"
}

// a database's own file and SQLite's beside it
var files = []string{"bridge.db", "bridge.db-wal", "bridge.db-shm", "store.db", "store.db-wal", "store.db-shm"}

type Guard struct {
	dir     string
	version string
	copied  bool
}

func (g *Guard) stamp() string   { return filepath.Join(g.dir, "libraries") }
func (g *Guard) copyDir() string { return filepath.Join(g.dir, "before-update") }

// in a copy, written last: it is whole
func (g *Guard) whole() string { return filepath.Join(g.copyDir(), "whole") }

// Before the databases in dir are opened by libraries of this version: brings
// back what a change cut short left, and copies them if the libraries changed.
func Before(dir, version string) (*Guard, error) {
	g := &Guard{dir: dir, version: version}
	if _, err := os.Stat(g.whole()); err == nil {
		if err = g.restore(); err != nil {
			return nil, fmt.Errorf("undoing an update cut short: %w", err)
		}
	}
	if err := os.RemoveAll(g.copyDir()); err != nil {
		return nil, err
	}
	if had, err := os.ReadFile(g.stamp()); err == nil && string(had) == version {
		return g, nil
	}
	if _, err := os.Stat(filepath.Join(dir, "bridge.db")); errors.Is(err, fs.ErrNotExist) {
		return g, nil // a new one
	}
	if err := os.Mkdir(g.copyDir(), 0o700); err != nil {
		return nil, err
	}
	for _, name := range []string{"bridge.db", "store.db"} {
		if err := copyDatabase(dir, g.copyDir(), name); err != nil {
			_ = os.RemoveAll(g.copyDir())
			return nil, fmt.Errorf("copying the database before an update: %w", err)
		}
	}
	if err := os.WriteFile(g.whole(), nil, 0o600); err != nil {
		_ = os.RemoveAll(g.copyDir())
		return nil, err
	}
	g.copied = true
	return g, nil
}

// Failed: the databases (closed by now) as they were
func (g *Guard) Failed() error {
	if !g.copied {
		return nil
	}
	if err := g.restore(); err != nil {
		return err
	}
	return os.RemoveAll(g.copyDir())
}

// Done: the libraries opened them. An error means that the copy could come
// back later, so the network must not connect.
func (g *Guard) Done() error {
	// first what makes it a copy
	if err := os.Remove(g.whole()); err != nil && !errors.Is(err, fs.ErrNotExist) {
		return err
	}
	_ = os.RemoveAll(g.copyDir())
	return os.WriteFile(g.stamp(), []byte(g.version), 0o600)
}

func (g *Guard) restore() error {
	for _, f := range files {
		to := filepath.Join(g.dir, f)
		if err := os.Remove(to); err != nil && !errors.Is(err, fs.ErrNotExist) {
			return err
		}
		if err := copyFile(filepath.Join(g.copyDir(), f), to); err != nil {
			return err
		}
	}
	return nil
}

// copyDatabase copies a database through SQLite: its files copied one by one
// while a connection still ends (it moves the -wal file's changes into the
// database, then deletes it) could lack the last changes. What SQLite can't
// read is copied as files, for whoever finds out what is wrong with it.
func copyDatabase(from, to, name string) error {
	src, dst := filepath.Join(from, name), filepath.Join(to, name)
	if _, err := os.Stat(src); errors.Is(err, fs.ErrNotExist) {
		return nil
	}
	err := backup(src, dst)
	if err == nil {
		// as the original's, readable by its owner only
		return os.Chmod(dst, 0o600)
	}
	for _, end := range []string{"", "-wal", "-shm"} {
		_ = os.Remove(dst + end)
		if fileErr := copyFile(src+end, dst+end); fileErr != nil {
			return errors.Join(err, fileErr)
		}
	}
	return nil
}

func backup(src, dst string) (err error) {
	ctx := context.Background()
	open := func(path, options string) (*sql.DB, *sql.Conn, error) {
		db, err := sql.Open("sqlite3", "file:"+path+options)
		if err != nil {
			return nil, nil, err
		}
		conn, err := db.Conn(ctx)
		if err != nil {
			_ = db.Close()
			return nil, nil, err
		}
		return db, conn, nil
	}
	fromDB, from, err := open(src, "?mode=rw&_busy_timeout=5000")
	if err != nil {
		return err
	}
	defer func() { err = errors.Join(err, from.Close(), fromDB.Close()) }()
	toDB, to, err := open(dst, "?_busy_timeout=5000")
	if err != nil {
		return err
	}
	defer func() { err = errors.Join(err, to.Close(), toDB.Close()) }()
	return to.Raw(func(t any) error {
		return from.Raw(func(f any) error {
			b, err := t.(*sqlite3.SQLiteConn).Backup("main", f.(*sqlite3.SQLiteConn), "main")
			if err != nil {
				return err
			}
			// (-1: all of it in one step, so nothing changes in between)
			done, err := b.Step(-1)
			if finish := b.Finish(); err == nil {
				err = finish
			}
			if err == nil && !done {
				err = errors.New("the database could not be copied whole")
			}
			return err
		})
	})
}

// copyFile: nothing to do when there is no such file
func copyFile(from, to string) (err error) {
	in, err := os.Open(from)
	if errors.Is(err, fs.ErrNotExist) {
		return nil
	} else if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.OpenFile(to, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o600)
	if err != nil {
		return err
	}
	if _, err = io.Copy(out, in); err == nil {
		err = out.Sync()
	}
	return errors.Join(err, out.Close())
}
