package api

import (
	"context"
	"strings"
	"testing"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

// any request in any form: an answer or an error, never a panic (the bridge is
// in the app's own process)
func FuzzRequest(f *testing.F) {
	if raceDetector {
		f.Skip("mautrix has a race of its own here")
	}
	ctx, cancel := context.WithCancel(context.Background())
	srv := &Server{Networks: map[string]*Network{}, Log: zerolog.Nop()}
	n := &Network{Name: "demo", Display: "Demo", Conn: &demo.Connector{}}
	srv.Networks["demo"], srv.Order = n, []string{"demo"}
	if err := n.Start(ctx, f.TempDir(), srv, zerolog.Nop()); err != nil {
		f.Fatal(err)
	}
	f.Cleanup(func() { cancel(); n.Stop() })
	for _, m := range []string{"chats", "history", "send", "send_media", "send_album", "cancel", "retry", "edit", "react", "redact", "read", "typing",
		"media", "takes", "people", "forward", "mute", "tag", "mark_unread", "star", "delete_for_me", "search", "login_start", "login_submit", "login_cancel", "session", "older"} {
		f.Add(m, []byte(`{"network":"demo","room":"!x","event":"$x","text":"%_\\","limit":-5,"events":["$a"],"files":[{}],"until":-1}`))
	}
	f.Add("history", []byte(`{"network":"demo","limit":1e99}`))
	f.Add("send", []byte(`[]`))
	f.Add("", []byte(``))
	f.Fuzz(func(t *testing.T, method string, params []byte) {
		if method == "demo_crash" || strings.HasPrefix(method, "login_wait") {
			return // (made to, and made to wait)
		}
		if _, err := srv.run(ctx, request{Method: method, Params: params}); err != nil && strings.Contains(err.Error(), "internal error in") {
			t.Errorf("%s panicked with %s", method, params)
		}
	})
}
