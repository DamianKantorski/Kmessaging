package api

import (
	"bufio"
	"context"
	"errors"
	"net"
	"sync"
)

// The API over a socket, a JSON object a line both ways: for trying the bridge
// without the app (cmd/kmessaging-bridged, tests/signal-live.py).

type client struct {
	conn   net.Conn
	out    chan []byte
	once   sync.Once
	mu     sync.Mutex // serializes enqueue with close; never send to a closed channel
	closed bool
}

func (c *client) send(raw []byte) bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.closed {
		return false
	}
	select {
	case c.out <- raw:
		return true
	default:
		return false
	}
}

func (c *client) close() {
	c.once.Do(func() {
		c.mu.Lock()
		c.closed = true
		close(c.out)
		_ = c.conn.Close()
		c.mu.Unlock()
	})
}

// Serve until ctx is done
func (s *Server) Serve(ctx context.Context, path string) error {
	l, err := listen(path)
	if err != nil {
		return err
	}
	go func() {
		<-ctx.Done()
		_ = l.Close()
	}()
	for {
		conn, err := l.Accept()
		if err != nil {
			if ctx.Err() != nil || errors.Is(err, net.ErrClosed) {
				s.mu.Lock()
				conns := make([]*Conn, 0, len(s.conns))
				for c := range s.conns {
					conns = append(conns, c)
				}
				s.mu.Unlock()
				for _, c := range conns {
					c.Close()
				}
				s.Finish()
				return nil
			}
			s.Log.Err(err).Msg("Accept failed")
			continue
		}
		c := &client{conn: conn, out: make(chan []byte, 4096)}
		side := s.Open(c.send, c.close)
		s.workers.Add(2)
		go func() { defer s.workers.Done(); c.writeLoop() }()
		go func() { defer s.workers.Done(); s.readLoop(ctx, c, side) }()
	}
}

func (c *client) writeLoop() {
	w := bufio.NewWriter(c.conn)
	for raw := range c.out {
		if _, err := w.Write(raw); err != nil {
			break
		}
		if err := w.WriteByte('\n'); err != nil {
			break
		}
		if len(c.out) == 0 {
			if err := w.Flush(); err != nil {
				break
			}
		}
	}
	c.close()
}

func (s *Server) readLoop(ctx context.Context, c *client, side *Conn) {
	defer side.Close()
	sc := bufio.NewScanner(c.conn)
	sc.Buffer(make([]byte, 64*1024), 16*1024*1024)
	for sc.Scan() {
		side.Request(ctx, sc.Bytes())
	}
	if err := sc.Err(); err != nil {
		s.Log.Warn().Err(err).Msg("Client request stream failed")
	}
}
