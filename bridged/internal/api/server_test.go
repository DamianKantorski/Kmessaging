package api

import (
	"context"
	"encoding/json"
	"net"
	"sync"
	"testing"

	"github.com/rs/zerolog"
)

func TestClientSendCloseIsRaceSafe(t *testing.T) {
	left, right := net.Pipe()
	defer right.Close()
	c := &client{conn: left, out: make(chan []byte, 8)}

	var wg sync.WaitGroup
	for i := 0; i < 16; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for j := 0; j < 100; j++ {
				c.send([]byte("{}\n"))
			}
		}()
	}
	c.close()
	wg.Wait()
	if c.send([]byte("late\n")) {
		t.Fatal("send succeeded after client close")
	}
}

// a bug in one request is that request's error, not the end of the app
func TestPanicIsAnError(t *testing.T) {
	// (a network that never started and doesn't say so)
	s := &Server{Networks: map[string]*Network{"x": {Name: "x"}}, Log: zerolog.Nop()}
	got := make(chan []byte, 1)
	c := s.Open(func(raw []byte) bool { got <- raw; return true }, nil)
	c.Request(context.Background(), []byte(`{"id":1,"method":"chats","params":{"network":"x"}}`))
	var m struct {
		ID    int
		Error struct{ Code string }
	}
	if err := json.Unmarshal(<-got, &m); err != nil || m.ID != 1 || m.Error.Code != "panic" {
		t.Fatalf("%+v, %v", m, err)
	}
	s.Finish()
}
