// Package api: what the app asks the bridge and what the bridge tells it, a
// JSON object each. It does not know what carries them: a Conn is one side
// that asks and is told, the app through the library (internal/core,
// cmd/libkmbridge) or a test through a socket (socket.go).
//
// Request:  {"id": 7, "method": "send", "params": {...}}
// Reply:    {"id": 7, "result": {...}}  or  {"id": 7, "error": {"code": "...", "message": "..."}}
// Update:   {"update": "event", "network": "messenger", ...} (to every Conn)
package api

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"runtime/debug"
	"sync"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

type Server struct {
	Version  string
	Networks map[string]*Network
	Order    []string
	Log      zerolog.Logger

	mu    sync.Mutex
	conns map[*Conn]struct{}

	loginMu sync.Mutex
	logins  map[string]*loginRun
	nextID  int

	workers sync.WaitGroup
}

// Conn: one side that asks and is told.
type Conn struct {
	s *Server
	// takes one message, whole; false: it can't, and the Conn is closed.
	// Called from any goroutine
	send func(raw []byte) bool
	gone func()
	// Bound in-flight work per side: it cannot create an unbounded number of
	// goroutines by asking faster than the requests complete.
	sem chan struct{}
	// Requests run side by side, except those that put something into a chat:
	// each waits for the one before, or a text would overtake the photos
	// whose files are still being copied.
	before chan struct{}
}

// Open: from now on send gets the updates and the replies. gone, if any, is
// called when the server gives this side up.
func (s *Server) Open(send func(raw []byte) bool, gone func()) *Conn {
	c := &Conn{s: s, send: send, gone: gone, sem: make(chan struct{}, 64)}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.conns == nil {
		s.conns = map[*Conn]struct{}{}
	}
	s.conns[c] = struct{}{}
	return c
}

// Close: nothing more is sent to it
func (c *Conn) Close() {
	c.s.mu.Lock()
	_, was := c.s.conns[c]
	delete(c.s.conns, c)
	c.s.mu.Unlock()
	if was && c.gone != nil {
		c.gone()
	}
}

// Notify: an update to every side
func (s *Server) Notify(u mx.Update) {
	raw, err := json.Marshal(u)
	if err != nil {
		s.Log.Err(err).Msg("Failed to encode update")
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	for c := range s.conns {
		if !c.send(raw) {
			// one that stops reading loses its connection, not the bridge
			s.Log.Warn().Msg("Client too slow, disconnecting it")
			delete(s.conns, c)
			if c.gone != nil {
				go c.gone()
			}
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

// Finish ends the logins under way and waits for the requests; their context
// is to be cancelled before.
func (s *Server) Finish() {
	s.cancelAllLogins()
	s.workers.Wait()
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

// Request runs one, given as it came; the reply goes to send. It returns at
// once, or when one of the 64 under way is done. Only from one goroutine.
func (c *Conn) Request(ctx context.Context, raw []byte) {
	s := c.s
	select {
	case c.sem <- struct{}{}:
	case <-ctx.Done():
		return
	}
	var req request
	if err := json.Unmarshal(raw, &req); err != nil {
		<-c.sem
		s.Log.Warn().Err(err).Msg("Bad request")
		return
	}
	var turn, after chan struct{}
	if inOrder[req.Method] {
		turn, after = c.before, make(chan struct{})
		c.before = after
	}
	s.workers.Add(1)
	go func() {
		defer s.workers.Done()
		defer func() { <-c.sem }()
		if after != nil {
			defer close(after)
		}
		if turn != nil {
			<-turn
		}
		c.handle(ctx, req)
	}()
}

// run: dispatch, where a bug in one request is that request's error: the
// bridge is in the app's own process and would take it down
func (s *Server) run(ctx context.Context, req request) (result any, err error) {
	defer func() {
		if p := recover(); p != nil {
			s.Log.Error().Str("method", req.Method).Any("panic", p).Str("stack", string(debug.Stack())).Msg("Request panicked")
			result, err = nil, errf("panic", "internal error in %s", req.Method)
		}
	}()
	return s.dispatch(ctx, req.Method, req.Params)
}

func (c *Conn) handle(ctx context.Context, req request) {
	s := c.s
	result, err := s.run(ctx, req)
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
	if !c.send(raw) {
		s.Log.Warn().Msg("Client reply queue full or closed; disconnecting client")
		c.Close()
	}
}
