package api

import (
	"net"
	"sync"
	"testing"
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
