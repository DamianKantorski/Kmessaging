// kmessaging-bridged: mautrix bridgev2 network connectors (Messenger, Instagram)
// for Kmessaging, without Matrix. The bridge core runs as in a mautrix
// bridge; its Matrix side is a local store, and the app talks to the daemon
// over a socket.
//
// SPDX-License-Identifier: AGPL-3.0-or-later
package main

import (
	"context"
	"flag"
	"fmt"
	"os"
	"os/signal"
	"path/filepath"
	"syscall"
	"time"

	"github.com/rs/zerolog"
	"go.mau.fi/mautrix-meta/pkg/connector"
	"go.mau.fi/mautrix-meta/pkg/igconnector"
	"maunium.net/go/mautrix/bridgev2"

	"github.com/DamianKantorski/kmessaging/bridged/internal/api"
	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

var version = "0.2.0"

func defaultDataDir() string {
	if d := os.Getenv("XDG_DATA_HOME"); d != "" {
		return filepath.Join(d, "kmessaging-bridged")
	}
	home, _ := os.UserHomeDir()
	return filepath.Join(home, ".local", "share", "kmessaging-bridged")
}

func defaultSocket() string {
	if d := os.Getenv("XDG_RUNTIME_DIR"); d != "" {
		return filepath.Join(d, "kmessaging-bridged.sock")
	}
	return filepath.Join(os.TempDir(), fmt.Sprintf("kmessaging-bridged-%d.sock", os.Getuid()))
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
	log := zerolog.New(zerolog.ConsoleWriter{Out: os.Stderr, TimeFormat: time.TimeOnly, NoColor: true}).
		Level(level).With().Timestamp().Logger()
	zerolog.DefaultContextLogger = &log

	if err := os.MkdirAll(*dataDir, 0o700); err != nil {
		log.Fatal().Err(err).Msg("Can't create the data directory")
	}

	srv := &api.Server{Version: version, Networks: map[string]*api.Network{}, Log: log}
	add := func(name, display string, conn bridgev2.NetworkConnector, configure func(any)) {
		srv.Networks[name] = &api.Network{Name: name, Display: display, Conn: conn, Configure: configure}
		srv.Order = append(srv.Order, name)
	}
	add("messenger", "Messenger", &connector.MetaConnector{}, func(cfg any) {
		// chats end-to-end encrypted with a PIN-protected history (Messenger's
		// secure storage): the login asks for the PIN, then their history comes
		cfg.(*connector.Config).E2EEBackfill = true
	})
	add("instagram", "Instagram", &igconnector.IGConnector{}, nil)
	if *withDemo {
		add("demo", "Demo", &demo.Connector{}, nil)
	}

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	ctx = log.WithContext(ctx)

	for _, name := range srv.Order {
		n := srv.Networks[name]
		if err := n.Start(ctx, *dataDir, srv, log); err != nil {
			log.Fatal().Err(err).Str("network", name).Msg("Network failed to start")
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
