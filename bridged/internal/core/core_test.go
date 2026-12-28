package core

import (
	"encoding/json"
	"errors"
	"fmt"
	"sync/atomic"
	"testing"
	"time"
)

type message struct {
	Update string
	ID     int
	Result map[string]any
	Error  any
}

func open(t *testing.T, dir string) (*Bridge, chan message, *atomic.Bool) {
	t.Helper()
	b, err := Open(Options{DataDir: dir, Version: "test", Demo: true})
	if err != nil {
		t.Fatal(err)
	}
	got, stopped := make(chan message, 4096), &atomic.Bool{}
	b.Start(func(raw []byte) {
		if stopped.Load() {
			t.Error("told after Stop")
		}
		var m message
		if err := json.Unmarshal(raw, &m); err != nil {
			t.Error(err)
		}
		got <- m
	})
	return b, got, stopped
}

func next(t *testing.T, got chan message, want func(message) bool) message {
	t.Helper()
	limit := time.After(20 * time.Second)
	for {
		select {
		case m := <-got:
			if want(m) {
				return m
			}
		case <-limit:
			t.Fatal("nothing came")
		}
	}
}

// what is asked before the networks are there waits for them; stopped and
// started again in one process, on the same data
func TestStartAskStop(t *testing.T) {
	dir := t.TempDir()
	for round := range 3 {
		b, got, stopped := open(t, dir)
		b.Send([]byte(`{"id":1,"method":"hello"}`))
		if m := next(t, got, func(message) bool { return true }); m.Update != "ready" {
			t.Fatalf("first came %+v", m)
		}
		m := next(t, got, func(m message) bool { return m.ID == 1 })
		if nets := m.Result["networks"].([]any); len(nets) < 4 {
			t.Fatalf("round %d: %d networks", round, len(nets))
		}
		if _, err := Open(Options{DataDir: dir}); !errors.Is(err, ErrInUse) {
			t.Fatalf("a second one on the same data: %v", err)
		}
		const n = 500
		for i := range n {
			b.Send(fmt.Appendf(nil, `{"id":%d,"method":"hello"}`, 100+i))
		}
		seen := map[int]bool{}
		for len(seen) < n {
			seen[next(t, got, func(m message) bool { return m.ID >= 100 }).ID] = true
		}
		if !b.Stop(15 * time.Second) {
			t.Fatal("did not stop")
		}
		stopped.Store(true)
		b.Send([]byte(`{"id":2,"method":"hello"}`))
	}
}

func TestStopWhileStarting(t *testing.T) {
	dir := t.TempDir()
	for range 5 {
		b, _, stopped := open(t, dir)
		if !b.Stop(15 * time.Second) {
			t.Fatal("did not stop")
		}
		stopped.Store(true)
	}
}
