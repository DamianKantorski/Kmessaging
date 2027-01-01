package api

import (
	"context"
	"encoding/json"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/rs/zerolog"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/id"

	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

type rig struct {
	t    *testing.T
	srv  *Server
	n    *Network
	room string
	// as the app does when it closes
	stop func()
}

func (r *rig) do(method string, params map[string]any) (map[string]any, error) {
	r.t.Helper()
	params["network"] = "demo"
	raw, _ := json.Marshal(params)
	res, err := r.srv.dispatch(context.Background(), method, raw)
	if err != nil {
		return nil, err
	}
	raw, _ = json.Marshal(res)
	var out map[string]any
	_ = json.Unmarshal(raw, &out)
	return out, nil
}

func (r *rig) must(method string, params map[string]any) map[string]any {
	r.t.Helper()
	out, err := r.do(method, params)
	if err != nil {
		r.t.Fatalf("%s: %v", method, err)
	}
	return out
}

func (r *rig) event(id string) *store.Event {
	e, err := r.n.Store.Event(context.Background(), id)
	if err != nil {
		r.t.Fatal(err)
	}
	return e
}

func (r *rig) wait(what string, ok func() bool) {
	r.t.Helper()
	for end := time.Now().Add(15 * time.Second); time.Now().Before(end); time.Sleep(20 * time.Millisecond) {
		if ok() {
			return
		}
	}
	r.t.Fatalf("still waiting: %s", what)
}

func (r *rig) status(id, status string) {
	r.t.Helper()
	r.wait(id+" "+status, func() bool { e := r.event(id); return e != nil && e.Status == status })
}

func (r *rig) text(s string) string {
	r.t.Helper()
	return r.must("send", map[string]any{"room": r.room, "text": s})["event"].(string)
}

// the demo network, logged in, with its group chat
func newRig(t *testing.T, together mx.Together) *rig {
	if raceDetector {
		// bridgev2 itself fills in people's names from two portals at once
		t.Skip("mautrix has a race of its own here")
	}
	ctx, cancel := context.WithCancel(context.Background())
	srv := &Server{Networks: map[string]*Network{}, Log: zerolog.Nop()}
	n := &Network{Name: "demo", Display: "Demo", Conn: &demo.Connector{}, Together: together}
	srv.Networks["demo"], srv.Order = n, []string{"demo"}
	if err := n.Start(ctx, t.TempDir(), srv, zerolog.Nop()); err != nil {
		t.Fatal(err)
	}
	r := &rig{t: t, srv: srv, n: n, stop: sync.OnceFunc(func() { cancel(); n.Stop() })}
	t.Cleanup(r.stop)
	p := r.must("login_start", map[string]any{"flow": "name"})["process"]
	r.must("login_submit", map[string]any{"process": p, "input": map[string]string{"name": "Alex", "style": "Classic"}})
	r.must("login_submit", map[string]any{"process": p, "input": map[string]string{"pin": ""}})
	r.wait("the group chat", func() bool {
		rooms, _ := n.Store.Rooms(ctx)
		for _, x := range rooms {
			if strings.HasPrefix(x.Name, "Weekend Hike") {
				r.room = x.ID
			}
		}
		return r.room != ""
	})
	return r
}

func (r *rig) pictures(n int) []map[string]any {
	var out []map[string]any
	for i := 0; i < n; i++ {
		p := filepath.Join(r.t.TempDir(), fmt.Sprintf("p%d.png", i))
		if err := os.WriteFile(p, []byte{0x89, 'P', 'N', 'G', byte(i)}, 0o600); err != nil {
			r.t.Fatal(err)
		}
		out = append(out, map[string]any{"path": p, "mime": "image/png", "kind": "image", "width": 100 + i, "height": 50})
	}
	return out
}

func TestTakingBack(t *testing.T) {
	r := newRig(t, nil)
	slow, next, last := r.text("slow one"), r.text("not begun"), r.text("the last")
	r.wait("the first to be on its way", func() bool { return r.n.MX.OnItsWay(slow) })

	// one that has not begun never leaves
	if res := r.must("cancel", map[string]any{"event": next}); res["later"] != false {
		t.Errorf("a waiting message: %v", res)
	}
	if r.event(next) != nil {
		t.Error("the cancelled message is still there")
	}
	// one on its way is undone once it is there
	if res := r.must("cancel", map[string]any{"event": slow}); res["later"] != true {
		t.Errorf("a message on its way: %v", res)
	}
	r.wait("the first undone", func() bool { e := r.event(slow); return e == nil || e.Redacted })
	// the others go on, and what is there can't be cancelled
	r.status(last, "sent")
	if _, err := r.do("cancel", map[string]any{"event": last}); err == nil {
		t.Error("a sent message was cancelled")
	}
	// one that failed goes too
	bad := r.text("fail")
	r.status(bad, "failed")
	r.must("cancel", map[string]any{"event": bad})
	if r.event(bad) != nil {
		t.Error("the failed message is still there")
	}
}

// a message is "sent" in the store a moment before it leaves the queue:
// cancelled right then it is too late, not undone at the other end
func TestCancelledAsItIsSent(t *testing.T) {
	r := newRig(t, nil)
	slow := r.text("slow one")
	r.wait("it to be on its way", func() bool { return r.n.MX.OnItsWay(slow) })
	if err := r.n.Store.SetStatus(context.Background(), slow, "sent", ""); err != nil {
		t.Fatal(err)
	}
	if res, err := r.do("cancel", map[string]any{"event": slow}); err == nil {
		t.Errorf("a sent message was cancelled: %v", res)
	}
	if r.n.MX.OnItsWay(slow) {
		t.Error("it is still in the queue")
	}
	if e := r.event(slow); e == nil || e.Redacted {
		t.Error("it was undone")
	}
}

func albumOf(t *testing.T, e *store.Event) (string, float64) {
	t.Helper()
	var c map[string]any
	if err := json.Unmarshal(e.Content, &c); err != nil {
		t.Fatal(err)
	}
	id, _ := c["km.album"].(string)
	part, _ := c["km.album_part"].(float64)
	return id, part
}

func ids(res map[string]any) []string {
	var out []string
	for _, v := range res["events"].([]any) {
		out = append(out, v.(string))
	}
	return out
}

// a network without albums: one message each, grouped here
func TestAlbumOneByOne(t *testing.T) {
	r := newRig(t, nil)
	evts := ids(r.must("send_album", map[string]any{"room": r.room, "caption": "Saturday", "files": r.pictures(3)}))
	if len(evts) != 3 {
		t.Fatalf("%d events", len(evts))
	}
	key, _ := albumOf(t, r.event(evts[0]))
	for i, evt := range evts {
		r.status(evt, "sent")
		if k, part := albumOf(t, r.event(evt)); k == "" || k != key || part != float64(i) {
			t.Errorf("picture %d: album %q part %v", i, k, part)
		}
		// how large it is goes along, or the other end guesses
		var c struct {
			Info struct{ W, H int }
		}
		if err := json.Unmarshal([]byte(r.event(evt).Content), &c); err != nil || c.Info.W != 100+i || c.Info.H != 50 {
			t.Errorf("picture %d: %dx%d %v", i, c.Info.W, c.Info.H, err)
		}
	}
}

// one with albums gets them at once, less those taken back, and the bridge
// knows them afterwards
func TestAlbumTogether(t *testing.T) {
	asked, proceed := make(chan int, 1), make(chan struct{})
	r := newRig(t, func(ctx context.Context, login *bridgev2.UserLogin, portal *bridgev2.Portal, items []*mx.AlbumItem, replyTo *database.Message) bool {
		asked <- len(items)
		<-proceed
		for i, it := range items {
			if !it.Begin() {
				continue
			}
			if i == 2 {
				it.Failed(fmt.Errorf("no room"))
				continue
			}
			it.Sent(&database.Message{ID: networkid.MessageID(fmt.Sprintf("album-%d", i)), SenderID: networkid.UserID(login.ID)})
		}
		return true
	})
	evts := ids(r.must("send_album", map[string]any{"room": r.room, "files": r.pictures(4)}))
	if n := <-asked; n != 4 {
		t.Fatalf("asked for %d", n)
	}
	r.must("cancel", map[string]any{"event": evts[1]})
	close(proceed)
	r.status(evts[0], "sent")
	r.status(evts[2], "failed")
	r.status(evts[3], "sent")
	if r.event(evts[1]) != nil {
		t.Error("the picture taken out is still there")
	}
	m, err := r.n.Bridge.DB.Message.GetPartByMXID(context.Background(), id.EventID(evts[3]))
	if err != nil || m == nil || m.ID != "album-3" {
		t.Errorf("the bridge's row: %+v, %v", m, err)
	}
	// it goes on with the next message
	r.status(r.text("after"), "sent")
}

// what is sent over the socket keeps its order: a big album, a small one, a text
func TestSendsKeepTheirOrder(t *testing.T) {
	r := newRig(t, nil)
	app, daemon := net.Pipe()
	defer app.Close()
	c := &client{conn: daemon, out: make(chan []byte, 256)}
	go c.writeLoop()
	go r.srv.readLoop(context.Background(), c, r.srv.Open(c.send, c.close))
	write := func(id int, method string, params map[string]any) {
		params["network"], params["room"] = "demo", r.room
		raw, _ := json.Marshal(map[string]any{"id": id, "method": method, "params": params})
		if _, err := app.Write(append(raw, '\n')); err != nil {
			t.Fatal(err)
		}
	}
	go func() {
		write(1, "send_album", map[string]any{"files": r.pictures(10)})
		write(2, "send_album", map[string]any{"files": r.pictures(2)})
		write(3, "send", map[string]any{"text": "after the photos"})
	}()
	got := map[float64][]string{}
	dec := json.NewDecoder(app)
	for len(got) < 3 {
		var m struct {
			ID     float64        `json:"id"`
			Result map[string]any `json:"result"`
		}
		if err := dec.Decode(&m); err != nil {
			t.Fatal(err)
		}
		if evt, ok := m.Result["event"].(string); ok {
			got[m.ID] = []string{evt}
		} else if m.Result["events"] != nil {
			got[m.ID] = ids(m.Result)
		}
	}
	var last, lastTS int64
	for _, id := range append(append(got[1], got[2]...), got[3]...) {
		if e := r.event(id); e.Seq <= last || e.TS <= lastTS {
			t.Fatalf("%s came before the one sent before it", id)
		} else {
			last, lastTS = e.Seq, e.TS
		}
	}
}

// albums stored before anything noted them: once, their first part too
func TestOldAlbumsAreMarked(t *testing.T) {
	r := newRig(t, nil)
	ctx := context.Background()
	evts := []string{r.text("a"), r.text("b"), r.text("c")}
	for _, id := range evts {
		r.status(id, "sent")
	}
	db := r.n.Bridge.DB
	for i, evt := range evts {
		// as the parts of one message
		if _, err := db.Exec(ctx, `UPDATE message SET id = 'mid.1', part_id = $1 WHERE mxid = $2`, []string{"", "1", "10"}[i], evt); err != nil {
			t.Fatal(err)
		}
	}
	if err := r.n.Store.Set(ctx, "albums_marked", ""); err != nil {
		t.Fatal(err)
	}
	if n, err := r.n.MX.MarkAlbums(ctx); err != nil || n < 3 {
		t.Fatalf("marked %d, %v", n, err)
	}
	for i, evt := range evts {
		if k, part := albumOf(t, r.event(evt)); k != "mid.1" || part != []float64{0, 1, 10}[i] {
			t.Errorf("%d: %q %v", i, k, part)
		}
	}
	if n, _ := r.n.MX.MarkAlbums(ctx); n != 0 {
		t.Errorf("marked again: %d", n)
	}
}

// what a chat takes is what its network's connector says of that chat
func TestTakes(t *testing.T) {
	r := newRig(t, nil)
	other := ""
	r.wait("the other chat", func() bool {
		rooms, _ := r.n.Store.Rooms(context.Background())
		for _, x := range rooms {
			if strings.HasPrefix(x.Name, "Marco") {
				other = x.ID
			}
		}
		return other != ""
	})
	kinds := func(room string) map[string]any {
		return r.must("takes", map[string]any{"room": room})["kinds"].(map[string]any)
	}
	// the group: photos and videos, no files
	group := kinds(r.room)
	if _, ok := group["file"]; ok || group["image"] == nil {
		t.Errorf("the group: %v", group)
	}
	if video, _ := group["video"].([]any); len(video) != 1 || video[0] != "video/mp4" {
		t.Errorf("the group: %v", group)
	}
	sizes := r.must("takes", map[string]any{"room": r.room})["sizes"].(map[string]any)
	if sizes["video"] != float64(25000000) || sizes["image"] != nil {
		t.Errorf("the group's limits: %v", sizes)
	}
	person := kinds(other)
	if file, _ := person["file"].([]any); len(file) != 1 || file[0] != "*/*" {
		t.Errorf("a person: %v", person)
	}
	if _, ok := person["video"]; ok {
		t.Errorf("a person: %v", person)
	}
	if _, err := r.do("takes", map[string]any{"room": "!none"}); err == nil {
		t.Error("a chat that isn't there")
	}
}
