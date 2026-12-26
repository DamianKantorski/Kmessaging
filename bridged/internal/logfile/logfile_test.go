package logfile

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestTurnsOver(t *testing.T) {
	path := filepath.Join(t.TempDir(), "d.log")
	l, err := Open(path, 100)
	if err != nil {
		t.Fatal(err)
	}
	line := strings.Repeat("x", 39) + "\n"
	for range 7 {
		if n, err := l.Write([]byte(line)); n != len(line) || err != nil {
			t.Fatal(n, err)
		}
	}
	size := func(p string) int {
		b, _ := os.ReadFile(p)
		return len(b)
	}
	if size(path) != 40 || size(path+".1") != 80 {
		t.Fatalf("%d and %d bytes", size(path), size(path+".1"))
	}
	if st, _ := os.Stat(path); st.Mode().Perm()&0o077 != 0 && os.PathSeparator == '/' {
		t.Fatal("others can read it")
	}
	// what is there goes on
	if l, err = Open(path, 100); err != nil {
		t.Fatal(err)
	}
	_, _ = l.Write([]byte(line))
	if size(path) != 80 {
		t.Fatal(size(path))
	}
}
