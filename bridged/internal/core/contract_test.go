package core

import (
	"encoding/json"
	"slices"
	"testing"
	"time"

	"github.com/DamianKantorski/kmessaging/bridged/internal/api"
)

// every method the app uses (api.dispatch)
var methods = []string{"chats", "chat", "members", "history", "older", "event", "search", "send", "send_media", "send_album",
	"cancel", "retry", "edit", "react", "redact", "read", "typing", "media", "takes", "people", "search_people", "start_chat",
	"create_group", "forward", "block", "mute", "tag", "mark_unread", "star", "delete_for_me", "played", "presence",
	"login_start", "login_submit", "login_wait", "login_cancel", "logout"}

// The real connectors, without an account: each network starts on an empty
// folder, says how to log in, and answers everything that is asked of it with
// a result or an error of its own, whatever is missing. (Nothing here goes out
// to a network: no login is begun.)
func TestEveryNetworkKeepsToTheContract(t *testing.T) {
	b, got, stopped := open(t, t.TempDir())
	defer func() {
		if !b.Stop(15 * time.Second) {
			t.Error("did not stop")
		}
		stopped.Store(true)
	}()
	ask := func(id int, method string, params map[string]any) message {
		raw, err := json.Marshal(map[string]any{"id": id, "method": method, "params": params})
		if err != nil {
			t.Fatal(err)
		}
		b.Send(raw)
		return next(t, got, func(m message) bool { return m.ID == id })
	}
	hello := ask(1, "hello", nil)
	var names []string
	id := 10
	for _, v := range hello.Result["networks"].([]any) {
		n := v.(map[string]any)
		name := n["name"].(string)
		names = append(names, name)
		t.Run(name, func(t *testing.T) {
			if n["failed"] != nil {
				t.Fatalf("did not start: %v", n["failed"])
			}
			if n["display"] == "" {
				t.Error("no name to show")
			}
			flows, _ := n["flows"].([]any)
			if len(flows) == 0 {
				t.Error("no way to log in")
			}
			for _, f := range flows {
				if f := f.(map[string]any); f["id"] == "" || f["name"] == nil {
					t.Errorf("a way to log in without a name: %v", f)
				}
			}
			if logins, _ := n["logins"].([]any); len(logins) != 0 {
				t.Errorf("logged in already: %v", logins)
			}
			id++
			if m := ask(id, "chats", map[string]any{"network": name}); m.Error != nil {
				t.Errorf("chats: %v", m.Error)
			} else if chats, _ := m.Result["chats"].([]any); len(chats) != 0 {
				t.Errorf("chats: %v", chats)
			}
			for _, method := range methods {
				for _, params := range []map[string]any{
					{"network": name},
					{"network": name, "room": "!none:" + name, "event": "$none", "events": []string{"$none"}, "rooms": []string{"!none"}, "text": "x", "user": "nobody",
						"path": "/nowhere", "files": []map[string]any{{"path": "/nowhere"}}, "process": "none", "flow": "none", "login": "none", "uri": "mxc://x/y", "tag": "m.favourite"},
				} {
					id++
					m := ask(id, method, params)
					if e, _ := m.Error.(map[string]any); e != nil && e["code"] == "panic" {
						t.Errorf("%s panicked with %v", method, params)
					}
				}
			}
		})
	}
	for _, want := range []string{"whatsapp", "messenger", "instagram", "demo"} {
		if !slices.Contains(names, want) {
			t.Errorf("no %s", want)
		}
	}
	// a network there is not
	for _, method := range methods {
		if method == "login_cancel" { // (goes by the login alone)
			continue
		}
		id++
		if m := ask(id, method, map[string]any{"network": "nowhere"}); m.Error == nil {
			t.Errorf("%s works for a network that is not there", method)
		}
	}
}

// what the networks are set up with here, over their own defaults
func TestNetworksAreConfigured(t *testing.T) {
	srv := &api.Server{Networks: map[string]*api.Network{}}
	addNetworks(srv, Options{Demo: true})
	if len(srv.Order) != len(srv.Networks) {
		t.Errorf("%d in order, %d networks", len(srv.Order), len(srv.Networks))
	}
	for name, n := range srv.Networks {
		if n.Conn.GetName().NetworkID == "" && name != "demo" {
			t.Errorf("%s: no id", name)
		}
		if c := n.Conn.GetCapabilities(); c == nil {
			t.Errorf("%s: no capabilities", name)
		}
	}
}
