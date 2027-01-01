package api

import (
	"context"
	"testing"

	"maunium.net/go/mautrix/id"
)

func TestBlock(t *testing.T) {
	r := newRig(t, nil)
	ctx := context.Background()
	blocked := func(room string) bool {
		got, err := r.n.Store.Room(ctx, room)
		if err != nil || got == nil {
			t.Fatal(err)
		}
		return got.Blocked
	}
	group, room := r.room, ""
	r.wait("a direct chat", func() bool {
		rooms, _ := r.n.Store.Rooms(ctx)
		for _, x := range rooms {
			if x.IsDM {
				room = x.ID
			}
		}
		return room != ""
	})
	r.must("block", map[string]any{"room": room, "block": true})
	if !blocked(room) {
		t.Fatal("not noted as blocked")
	}
	portal, err := r.n.Bridge.GetPortalByMXID(ctx, id.RoomID(room))
	if err != nil || !portal.UserBlocked {
		t.Fatal("the bridge doesn't know:", err)
	}
	// from the bridge's own, as after an update of the app
	if err = r.n.Store.SetBlocked(ctx, nil); err != nil || blocked(room) {
		t.Fatal("still blocked:", err)
	}
	if err = r.n.readBlocked(ctx); err != nil || !blocked(room) {
		t.Fatal("not read from the bridge:", err)
	}
	r.must("block", map[string]any{"room": room, "block": false})
	if blocked(room) {
		t.Fatal("still blocked")
	}
	// a group has nobody to block
	if _, err = r.do("block", map[string]any{"room": group, "block": true}); err == nil {
		t.Fatal("blocked a group")
	}
}
