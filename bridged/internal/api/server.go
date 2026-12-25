// Package api: the daemon's socket, JSON lines both ways.
//
// Request:  {"id": 7, "method": "send", "params": {...}}
// Reply:    {"id": 7, "result": {...}}  or  {"id": 7, "error": {"code": "...", "message": "..."}}
// Update:   {"update": "event", "network": "messenger", ...} (pushed to every client)
package api

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"sync"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

type Server struct {
	Version  string
	Networks map[string]*Network
	Order    []string
	Log      zerolog.Logger

	mu      sync.Mutex
	clients map[*client]struct{}

	loginMu sync.Mutex
	logins  map[string]*loginRun
	nextID  int

	workers sync.WaitGroup
}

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

// Notify: an update to every connected client
func (s *Server) Notify(u mx.Update) {
	raw, err := json.Marshal(u)
	if err != nil {
		s.Log.Err(err).Msg("Failed to encode update")
		return
	}
	raw = append(raw, '\n')
	s.mu.Lock()
	defer s.mu.Unlock()
	for c := range s.clients {
		if !c.send(raw) {
			// a client that stops reading loses its connection, not the daemon
			s.Log.Warn().Msg("Client too slow, disconnecting it")
			delete(s.clients, c)
			go c.close()
		}
	}
}

func (s *Server) cancelAllLogins() {
	s.loginMu.Lock()
	runs := make([]*loginRun, 0, len(s.logins))
	for _, run := range s.logins {
		runs = append(runs, run)
	}
	s.logins = make(map[string]*loginRun)
	s.loginMu.Unlock()

	for _, run := range runs {
		run.mu.Lock()
		run.cancelled = true
		run.busy = false
		waitCancel := run.cancel
		baseCancel := run.baseCancel
		run.mu.Unlock()
		if waitCancel != nil {
			waitCancel()
		}
		if baseCancel != nil {
			baseCancel()
		}
		run.proc.Cancel()
	}
}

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
				for c := range s.clients {
					delete(s.clients, c)
					c.close()
				}
				s.mu.Unlock()
				s.cancelAllLogins()
				s.workers.Wait()
				return nil
			}
			s.Log.Err(err).Msg("Accept failed")
			continue
		}
		c := &client{conn: conn, out: make(chan []byte, 4096)}
		s.mu.Lock()
		if s.clients == nil {
			s.clients = map[*client]struct{}{}
		}
		s.clients[c] = struct{}{}
		s.mu.Unlock()
		s.workers.Add(2)
		go func() { defer s.workers.Done(); s.writeLoop(c) }()
		go func() { defer s.workers.Done(); s.readLoop(ctx, c) }()
	}
}

func (s *Server) writeLoop(c *client) {
	w := bufio.NewWriter(c.conn)
	for raw := range c.out {
		if _, err := w.Write(raw); err != nil {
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

type request struct {
	ID     json.RawMessage `json:"id"`
	Method string          `json:"method"`
	Params json.RawMessage `json:"params"`
}

type apiError struct {
	Code    string `json:"code"`
	Message string `json:"message"`
}

func (e *apiError) Error() string { return e.Message }

func errf(code, format string, args ...any) *apiError {
	return &apiError{Code: code, Message: fmt.Sprintf(format, args...)}
}

var inOrder = map[string]bool{"send": true, "send_media": true, "send_album": true, "forward": true, "retry": true}

func (s *Server) readLoop(ctx context.Context, c *client) {
	defer func() {
		s.mu.Lock()
		delete(s.clients, c)
		s.mu.Unlock()
		c.close()
	}()
	sc := bufio.NewScanner(c.conn)
	sc.Buffer(make([]byte, 64*1024), 16*1024*1024)
	// Bound in-flight work per client. A client cannot create an unbounded
	// number of goroutines by streaming requests faster than they complete.
	sem := make(chan struct{}, 64)
	// Requests run side by side, except those that put something into a chat:
	// each waits for the one before, or a text would overtake the photos
	// whose files are still being copied.
	var before chan struct{}
	for sc.Scan() {
		select {
		case sem <- struct{}{}:
		case <-ctx.Done():
			return
		}
		var req request
		if err := json.Unmarshal(sc.Bytes(), &req); err != nil {
			<-sem
			s.Log.Warn().Err(err).Msg("Bad request line")
			continue
		}
		var turn, after chan struct{}
		if inOrder[req.Method] {
			turn, after = before, make(chan struct{})
			before = after
		}
		s.workers.Add(1)
		go func() {
			defer s.workers.Done()
			defer func() { <-sem }()
			if after != nil {
				defer close(after)
			}
			if turn != nil {
				<-turn
			}
			s.handle(ctx, c, req)
		}()
	}
	if err := sc.Err(); err != nil {
		s.Log.Warn().Err(err).Msg("Client request stream failed")
	}
}

func (s *Server) handle(ctx context.Context, c *client, req request) {
	result, err := s.dispatch(ctx, req.Method, req.Params)
	resp := map[string]any{"id": req.ID}
	if err != nil {
		var ae *apiError
		if !errors.As(err, &ae) {
			ae = &apiError{Code: "error", Message: err.Error()}
		}
		resp["error"] = ae
	} else {
		if result == nil {
			result = map[string]any{}
		}
		resp["result"] = result
	}
	raw, err := json.Marshal(resp)
	if err != nil {
		s.Log.Err(err).Str("method", req.Method).Msg("Failed to encode reply")
		return
	}
	if !c.send(append(raw, '\n')) {
		s.Log.Warn().Msg("Client reply queue full or closed; disconnecting client")
		s.mu.Lock()
		delete(s.clients, c)
		s.mu.Unlock()
		c.close()
	}
}
