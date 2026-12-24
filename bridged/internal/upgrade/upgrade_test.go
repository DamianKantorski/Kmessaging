package upgrade

import (
	"os"
	"path/filepath"
	"testing"
)

func write(t *testing.T, dir, name, text string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0o600); err != nil {
		t.Fatal(err)
	}
}

func expect(t *testing.T, dir, name, want string) {
	t.Helper()
	got, err := os.ReadFile(filepath.Join(dir, name))
	if err != nil {
		got = []byte("(none)")
	}
	if string(got) != want {
		t.Fatalf("%s = %q, want %q", name, got, want)
	}
}

func before(t *testing.T, dir, version string) *Guard {
	t.Helper()
	g, err := Before(dir, version)
	if err != nil {
		t.Fatal(err)
	}
	return g
}

func TestFailedChangeIsUndone(t *testing.T) {
	dir := t.TempDir()
	write(t, dir, "bridge.db", "old")
	write(t, dir, "store.db", "old")
	g := before(t, dir, "v2")
	write(t, dir, "bridge.db", "half")
	write(t, dir, "bridge.db-wal", "half")
	if err := g.Failed(); err != nil {
		t.Fatal(err)
	}
	expect(t, dir, "bridge.db", "old")
	expect(t, dir, "bridge.db-wal", "(none)")
	expect(t, dir, "libraries", "(none)")
	expect(t, dir, "before-update/whole", "(none)")
}

func TestChangeCutShortIsUndone(t *testing.T) {
	dir := t.TempDir()
	write(t, dir, "bridge.db", "old")
	before(t, dir, "v2")
	write(t, dir, "bridge.db", "half")
	// the daemon was killed; the next one, of either version
	before(t, dir, "v1")
	expect(t, dir, "bridge.db", "old")
}

// once connected, a copy must not come back
func TestNoCopyAfterDone(t *testing.T) {
	dir := t.TempDir()
	write(t, dir, "bridge.db", "old")
	g := before(t, dir, "v2")
	write(t, dir, "bridge.db", "new")
	if err := g.Done(); err != nil {
		t.Fatal(err)
	}
	expect(t, dir, "before-update/bridge.db", "(none)")
	g = before(t, dir, "v2")
	if g.copied {
		t.Fatal("copied again for the same libraries")
	}
	write(t, dir, "bridge.db", "newer")
	if err := g.Failed(); err != nil {
		t.Fatal(err)
	}
	before(t, dir, "v2")
	expect(t, dir, "bridge.db", "newer")
}

func TestHalfMadeCopyIsIgnored(t *testing.T) {
	dir := t.TempDir()
	write(t, dir, "bridge.db", "good")
	if err := os.Mkdir(filepath.Join(dir, "before-update"), 0o700); err != nil {
		t.Fatal(err)
	}
	write(t, dir, "before-update/bridge.db", "half")
	before(t, dir, "v2")
	expect(t, dir, "bridge.db", "good")
	expect(t, dir, "before-update/bridge.db", "good")
}

func TestNewAccountHasNothingToCopy(t *testing.T) {
	if before(t, t.TempDir(), "v1").copied {
		t.Fatal("copied an empty folder")
	}
}
