//go:build !windows

package core

import (
	"os"
	"path/filepath"
	"testing"
)

func TestOwnTemp(t *testing.T) {
	data := t.TempDir()
	t.Setenv("TMPDIR", "/not/ours")
	left := filepath.Join(data, "tmp", "kmb-upload-1")
	if err := os.MkdirAll(filepath.Dir(left), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(left, []byte("half"), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := ownTemp(data); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(left); !os.IsNotExist(err) {
		t.Error("what a killed bridge left is still there:", err)
	}
	f, err := os.CreateTemp("", "kmb-upload-*")
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	if filepath.Dir(f.Name()) != filepath.Join(data, "tmp") {
		t.Error("a temporary file is in", f.Name())
	}
}
