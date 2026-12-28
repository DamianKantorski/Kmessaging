// kmessaging-bridged: the bridge as a program, with a socket in place of the
// app. For trying it alone (tests/signal-live.py, a debug log); the app has it
// inside, as a library (cmd/libkmbridge), and no package carries this program.
//
// SPDX-License-Identifier: AGPL-3.0-or-later
package main

import (
	"flag"
	"fmt"
	"os"
	"os/signal"
	"path/filepath"
	"syscall"

	"github.com/DamianKantorski/kmessaging/bridged/internal/core"
)

var version = "0.5.0"

func main() {
	dataDir := flag.String("data", "", "where the networks keep their databases and media (required)")
	socket := flag.String("socket", "", "the socket to listen on (required)")
	withDemo := flag.Bool("demo", os.Getenv("KMESSAGING_BRIDGED_DEMO") == "1", "add the demo network (for testing)")
	debug := flag.Bool("debug", false, "debug logging")
	showVersion := flag.Bool("version", false, "print the version and exit")
	flag.Parse()
	if *showVersion {
		fmt.Println(version)
		return
	}
	if *dataDir == "" || *socket == "" {
		flag.Usage()
		os.Exit(2)
	}
	dir, err := filepath.Abs(*dataDir)
	if err != nil {
		dir = *dataDir
	}
	b, err := core.Open(core.Options{DataDir: dir, Version: version, Demo: *withDemo, Debug: *debug})
	if err != nil {
		fmt.Fprintln(os.Stderr, "kmessaging-bridged:", err)
		os.Exit(1)
	}
	ctx, stop := signal.NotifyContext(b.Context(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	b.StartNetworks()
	b.Log.Info().Str("socket", *socket).Msg("Listening")
	if err = b.Server.Serve(ctx, *socket); err != nil {
		b.Log.Err(err).Msg("Socket failed")
	}
	b.Close()
	_ = os.Remove(*socket)
	if err != nil {
		os.Exit(1)
	}
}
