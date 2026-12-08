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
	"os"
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
}

type client struct {
	conn net.Conn
	out  chan []byte
	once sync.Once
}

func (c *client) close() {
	c.once.Do(func() {
		close(c.out)
		_ = c.conn.Close()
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
		select {
		case c.out <- raw:
		default:
			// a client that stops reading loses its connection, not the daemon
			s.Log.Warn().Msg("Client too slow, disconnecting it")
			delete(s.clients, c)
			go c.close()
		}
	}
}

func (s *Server) Serve(ctx context.Context, path string) error {
	_ = os.Remove(path)
	l, err := net.Listen("unix", path)
	if err != nil {
		return err
	}
	_ = os.Chmod(path, 0o600)
	go func() {
		<-ctx.Done()
		_ = l.Close()
	}()
	for {
		conn, err := l.Accept()
		if err != nil {
			if ctx.Err() != nil {
				return nil
			}
			if errors.Is(err, net.ErrClosed) {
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
		go s.writeLoop(c)
		go s.readLoop(ctx, c)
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

func (s *Server) readLoop(ctx context.Context, c *client) {
	defer func() {
		s.mu.Lock()
		delete(s.clients, c)
		s.mu.Unlock()
		c.close()
	}()
	sc := bufio.NewScanner(c.conn)
	sc.Buffer(make([]byte, 64*1024), 16*1024*1024)
	for sc.Scan() {
		var req request
		if err := json.Unmarshal(sc.Bytes(), &req); err != nil {
			s.Log.Warn().Err(err).Msg("Bad request line")
			continue
		}
		go s.handle(ctx, c, req)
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
	defer func() { _ = recover() }() // the client may be gone
	c.out <- append(raw, '\n')
}
