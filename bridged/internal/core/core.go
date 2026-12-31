// Package core: the bridge itself, mautrix bridgev2 network connectors
// (WhatsApp, Messenger, Instagram, Signal) for Kmessaging, without Matrix. The
// bridge core runs as in a mautrix bridge; its Matrix side is a local store.
// Whoever holds a Bridge asks and is told in JSON (internal/api) and is
// otherwise unknown to it: the app through cmd/libkmbridge, or a test through
// cmd/kmessaging-bridged.
package core

import (
	"context"
	"encoding/json"
	"errors"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"sync"
	"time"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/api"
	"github.com/DamianKantorski/kmessaging/bridged/internal/datalock"
	"github.com/DamianKantorski/kmessaging/bridged/internal/logfile"
)

type Options struct {
	// where the networks keep their databases and media
	DataDir string `json:"data_dir"`
	// the app's, for the log and "hello"
	Version string `json:"version"`
	// add the demo network (for testing)
	Demo bool `json:"demo"`
	// debug logging
	Debug bool `json:"debug"`
}

// ErrInUse: another bridge has the data open. Two on one database would break
// the encryption sessions, so the second does not start.
var ErrInUse = datalock.ErrInUse

type Bridge struct {
	Server *api.Server
	Log    zerolog.Logger

	opts   Options
	lock   *datalock.Lock
	ctx    context.Context
	cancel context.CancelFunc

	// what is asked, in order, until the networks are there
	inMu   sync.Mutex
	in     [][]byte
	inMore chan struct{}

	outMu sync.Mutex
	emit  func([]byte)

	done chan struct{}
}

// zerolog's own settings are the whole process's, and read without a lock. A
// bridge opened after another was stopped leaves them: something of the first
// may still be writing its last line.
var defaultLog sync.Once

func init() {
	// (seconds alone don't tell in a report what came first)
	zerolog.TimeFieldFormat = time.RFC3339Nano
}

// Open takes the data folder; the networks start with Run or Start.
func Open(opts Options) (*Bridge, error) {
	if opts.DataDir == "" || !filepath.IsAbs(opts.DataDir) {
		return nil, errors.New("the data folder must be an absolute path")
	}
	if err := os.MkdirAll(opts.DataDir, 0o700); err != nil {
		return nil, err
	}
	lock, err := datalock.Take(filepath.Join(opts.DataDir, "lock"))
	if err != nil {
		return nil, err
	}
	level := zerolog.InfoLevel
	if opts.Debug {
		level = zerolog.DebugLevel
	}
	var out io.Writer = zerolog.ConsoleWriter{Out: os.Stderr, TimeFormat: time.TimeOnly, NoColor: true}
	// (what a library writes past the log, like the raw answers of Meta's
	// servers, is not in the file)
	if file, err := logfile.Open(filepath.Join(opts.DataDir, "daemon.log"), 2<<20); err == nil {
		out = zerolog.MultiLevelWriter(out, zerolog.ConsoleWriter{Out: file, TimeFormat: "2006-01-02 15:04:05.000", NoColor: true})
	}
	log := zerolog.New(out).Level(level).With().Timestamp().Logger()
	defaultLog.Do(func() { zerolog.DefaultContextLogger = &log })
	log.Info().Str("version", opts.Version).Str("system", runtime.GOOS).Msg("bridge")
	if runtime.GOOS == "android" {
		if err := ownTemp(opts.DataDir); err != nil {
			log.Err(err).Msg("No folder for temporary files")
		}
	}

	b := &Bridge{
		Server: &api.Server{Version: opts.Version, Networks: map[string]*api.Network{}, Log: log},
		Log:    log, opts: opts, lock: lock,
		inMore: make(chan struct{}, 1), done: make(chan struct{}),
	}
	b.ctx, b.cancel = context.WithCancel(log.WithContext(context.Background()))
	addNetworks(b.Server, opts)
	return b, nil
}

// Context: done when the bridge is told to stop
func (b *Bridge) Context() context.Context { return b.ctx }

// StartNetworks opens every network's databases; the accounts connect on
// their own time.
func (b *Bridge) StartNetworks() {
	for _, name := range b.Server.Order {
		if b.ctx.Err() != nil {
			return
		}
		if err := b.Server.Networks[name].Start(b.ctx, b.opts.DataDir, b.Server, b.Log); err != nil {
			// the others work without it; the app says why
			b.Log.Err(err).Str("network", name).Msg("Network failed to start")
		}
	}
}

// Close stops the networks, side by side, and lets the data folder go.
func (b *Bridge) Close() {
	b.cancel()
	b.Log.Info().Msg("Stopping")
	b.Server.Finish()
	var wg sync.WaitGroup
	for _, name := range b.Server.Order {
		wg.Add(1)
		go func() {
			defer wg.Done()
			b.Server.Networks[name].Stop()
		}()
	}
	wg.Wait()
	b.Log.Info().Msg("Stopped")
	b.lock.Release()
}

// Start runs the bridge for one side: emit gets its messages, one at a time,
// from now on until Stop returns, the first {"update":"ready"}. It must
// return soon and not call Stop.
func (b *Bridge) Start(emit func([]byte)) {
	b.emit = emit
	go b.run()
}

func (b *Bridge) tell(raw []byte) bool {
	b.outMu.Lock()
	defer b.outMu.Unlock()
	if b.emit != nil {
		b.emit(raw)
	}
	return true
}

func (b *Bridge) run() {
	defer close(b.done)
	defer b.Close()
	b.StartNetworks()
	if b.ctx.Err() != nil {
		return
	}
	side := b.Server.Open(b.tell, nil)
	defer side.Close()
	ready, _ := json.Marshal(map[string]any{"update": "ready", "version": b.opts.Version, "api": api.APIRevision})
	b.tell(ready)
	for {
		b.inMu.Lock()
		asked := b.in
		b.in = nil
		b.inMu.Unlock()
		for _, raw := range asked {
			side.Request(b.ctx, raw)
		}
		select {
		case <-b.inMore:
		case <-b.ctx.Done():
			return
		}
	}
}

// Send asks something; it never waits. raw is the bridge's from now on.
func (b *Bridge) Send(raw []byte) {
	b.inMu.Lock()
	b.in = append(b.in, raw)
	b.inMu.Unlock()
	select {
	case b.inMore <- struct{}{}:
	default:
	}
}

// Stop ends it, in the time given at most; true if all of it ended. Nothing
// is emitted once it has returned.
func (b *Bridge) Stop(limit time.Duration) bool {
	b.cancel()
	ended := false
	select {
	case <-b.done:
		ended = true
	case <-time.After(limit):
		b.Log.Warn().Msg("Did not stop in time")
	}
	b.outMu.Lock()
	b.emit = nil
	b.outMu.Unlock()
	return ended
}
