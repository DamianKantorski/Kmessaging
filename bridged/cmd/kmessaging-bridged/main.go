// kmessaging-bridged: mautrix bridgev2 network connectors (WhatsApp, Messenger,
// Instagram, Signal) for Kmessaging, without Matrix. The bridge core runs as in a mautrix
// bridge; its Matrix side is a local store, and the app talks to the daemon
// over a socket.
//
// SPDX-License-Identifier: AGPL-3.0-or-later
package main

import (
	"context"
	"flag"
	"fmt"
	"io"
	"os"
	"os/signal"
	"path/filepath"
	"runtime"
	"strings"
	"syscall"
	"time"

	"github.com/rs/zerolog"
	"go.mau.fi/mautrix-meta/pkg/connector"
	"go.mau.fi/mautrix-meta/pkg/igconnector"
	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"maunium.net/go/mautrix/bridgev2"

	"github.com/DamianKantorski/kmessaging/bridged/internal/album"
	"github.com/DamianKantorski/kmessaging/bridged/internal/api"
	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
	"github.com/DamianKantorski/kmessaging/bridged/internal/logfile"
)

var version = "0.5.0"

type addFunc = func(name, display string, conn bridgev2.NetworkConnector, configure func(any)) *api.Network

// set by signal.go, in builds with Signal
var addSignal func(addFunc)

// name: the program's own name, which its data and socket are named after:
// kmessaging-bridged for the stable app, kmessaging-dev-bridged for the
// development one, so the two run side by side with their own accounts
func name() string {
	n := strings.TrimSuffix(filepath.Base(os.Args[0]), ".exe")
	if n == "" || n == "." || n == "/" || n == `\` {
		return "kmessaging-bridged"
	}
	return n
}

func defaultDataDir() string {
	if runtime.GOOS == "windows" {
		// %LOCALAPPDATA%\kmessaging-bridged, where the app counts it (Storage)
		if d := os.Getenv("LOCALAPPDATA"); d != "" {
			return filepath.Join(d, name())
		}
	}
	if d := os.Getenv("XDG_DATA_HOME"); d != "" {
		return filepath.Join(d, name())
	}
	home, _ := os.UserHomeDir()
	return filepath.Join(home, ".local", "share", name())
}

func defaultSocket() string {
	if runtime.GOOS == "windows" {
		// a named pipe; the app opens the same name (bridge.cpp)
		return `\\.\pipe\` + name() + "-" + os.Getenv("USERNAME")
	}
	if d := os.Getenv("XDG_RUNTIME_DIR"); d != "" {
		return filepath.Join(d, name()+".sock")
	}
	return filepath.Join(os.TempDir(), fmt.Sprintf("%s-%d.sock", name(), os.Getuid()))
}

func main() {
	dataDir := flag.String("data", defaultDataDir(), "where the networks keep their databases and media")
	socket := flag.String("socket", defaultSocket(), "the socket the app connects to")
	withDemo := flag.Bool("demo", os.Getenv("KMESSAGING_BRIDGED_DEMO") == "1", "add the demo network (for testing)")
	debug := flag.Bool("debug", false, "debug logging")
	showVersion := flag.Bool("version", false, "print the version and exit")
	flag.Parse()
	if *showVersion {
		fmt.Println(version)
		return
	}

	level := zerolog.InfoLevel
	if *debug {
		level = zerolog.DebugLevel
	}
	// (seconds alone don't tell in a report what came first)
	zerolog.TimeFieldFormat = time.RFC3339Nano
	var out io.Writer = zerolog.ConsoleWriter{Out: os.Stderr, TimeFormat: time.TimeOnly, NoColor: true}
	err := os.MkdirAll(*dataDir, 0o700)
	if err == nil {
		// (what a library writes past the log, like the raw answers of
		// Meta's servers, is not in the file)
		if file, err := logfile.Open(filepath.Join(*dataDir, "daemon.log"), 2<<20); err == nil {
			out = zerolog.MultiLevelWriter(out, zerolog.ConsoleWriter{Out: file, TimeFormat: "2006-01-02 15:04:05.000", NoColor: true})
		}
	}
	log := zerolog.New(out).Level(level).With().Timestamp().Logger()
	zerolog.DefaultContextLogger = &log
	if err != nil {
		log.Fatal().Err(err).Msg("Can't create the data directory")
	}
	log.Info().Str("version", version).Str("system", runtime.GOOS).Msg("kmessaging-bridged")

	srv := &api.Server{Version: version, Networks: map[string]*api.Network{}, Log: log}
	add := func(name, display string, conn bridgev2.NetworkConnector, configure func(any)) *api.Network {
		srv.Networks[name] = &api.Network{Name: name, Display: display, Conn: conn, Configure: configure}
		srv.Order = append(srv.Order, name)
		return srv.Networks[name]
	}
	add("whatsapp", "WhatsApp", &waconnector.WhatsAppConnector{}, func(cfg any) {
		c := cfg.(*waconnector.Config)
		// how the phone lists this device (Linked devices), a desktop one
		c.OSName = "Kmessaging"
		c.BrowserName = "desktop"
		// names as the phone shows them, without the bridge's " (WA)"
		c.DisplaynameTemplate = `{{or .FullName .BusinessName .PushName .Phone .RedactedPhone "Unknown user"}}`
		// the app has no room for the status broadcast "chat" (yet)
		c.EnableStatusBroadcast = false
		// archived chats as Matrix clients tag them (pinned: m.favourite)
		c.ArchiveTag = "m.lowpriority"
		// polls as text the app rewrites (their MSC3381 part says what's in them)
		c.ExtEvPolls = false
		if err := c.PostProcess(); err != nil {
			panic(err)
		}
	})
	add("messenger", "Messenger", &connector.MetaConnector{}, func(cfg any) {
		// chats end-to-end encrypted with a PIN-protected history (Messenger's
		// secure storage): the login asks for the PIN, then their history comes
		cfg.(*connector.Config).E2EEBackfill = true
	})
	add("instagram", "Instagram", &igconnector.IGConnector{}, nil)
	if addSignal != nil {
		addSignal(add)
	}
	if *withDemo {
		add("demo", "Demo", &demo.Connector{}, nil)
	}
	// Instagram's connector sends one picture a message: only grouped here
	srv.Networks["whatsapp"].Together = album.WhatsApp
	srv.Networks["messenger"].Together = album.Messenger

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	ctx = log.WithContext(ctx)

	for _, name := range srv.Order {
		n := srv.Networks[name]
		if err := n.Start(ctx, *dataDir, srv, log); err != nil {
			// the others work without it; the app says why
			log.Err(err).Str("network", name).Msg("Network failed to start")
		}
	}
	log.Info().Str("socket", *socket).Str("version", version).Msg("Listening")
	if err := srv.Serve(ctx, *socket); err != nil {
		log.Fatal().Err(err).Msg("Socket failed")
	}
	log.Info().Msg("Stopping")
	for _, name := range srv.Order {
		srv.Networks[name].Stop()
	}
	_ = os.Remove(*socket)
}
