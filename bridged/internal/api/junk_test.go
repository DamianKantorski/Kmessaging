package api

import (
	"bytes"
	"os"
	"path/filepath"
	"testing"
)

// writeJunk puts something that is no database there; the answer says whether
// it is still the same
func writeJunk(t *testing.T, dir, name string) func() bool {
	t.Helper()
	data := bytes.Repeat([]byte("no database, but somebody's only copy. "), 500)
	if err := os.MkdirAll(dir, 0o700); err != nil {
		t.Fatal(err)
	}
	file := filepath.Join(dir, name)
	if err := os.WriteFile(file, data, 0o600); err != nil {
		t.Fatal(err)
	}
	return func() bool {
		now, err := os.ReadFile(file)
		return err == nil && bytes.Equal(now, data)
	}
}
