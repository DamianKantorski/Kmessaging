package datalock

import (
	"errors"
	"path/filepath"
	"testing"
)

func TestOneAtATime(t *testing.T) {
	path := filepath.Join(t.TempDir(), "lock")
	a, err := Take(path)
	if err != nil {
		t.Fatal(err)
	}
	if _, err = Take(path); !errors.Is(err, ErrInUse) {
		t.Fatalf("a second one: %v", err)
	}
	a.Release()
	b, err := Take(path)
	if err != nil {
		t.Fatal(err)
	}
	b.Release()
}
