package api

import (
	"context"
	"encoding/json"
	"strconv"
	"strings"
	"sync"

	"go.mau.fi/util/l10n"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/event"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

type loginRun struct {
	mu         sync.Mutex
	net        *Network
	proc       bridgev2.LoginProcess
	step       *bridgev2.LoginStep
	ctx        context.Context
	baseCancel context.CancelFunc
	cancel     context.CancelFunc
	waiting    bool
	busy       bool
	cancelled  bool
}

type netParams struct {
	Network string `json:"network"`
}

func (s *Server) network(name string) (*Network, error) {
	n := s.Networks[name]
	if n == nil {
		return nil, errf("no_network", "no network %q", name)
	}
	if n.Failed != "" {
		return nil, errf("network_failed", "%s did not start: %s", n.Display, n.Failed)
	}
	return n, nil
}

func decode[T any](raw json.RawMessage) (T, error) {
	var v T
	if len(raw) == 0 {
		return v, nil
	}
	if err := json.Unmarshal(raw, &v); err != nil {
		return v, errf("bad_params", "%v", err)
	}
	return v, nil
}

func (s *Server) dispatch(ctx context.Context, method string, raw json.RawMessage) (any, error) {
	switch method {
	case "hello":
		return s.hello(), nil
	case "login_start":
		return s.loginStart(ctx, raw)
	case "login_submit":
		return s.loginSubmit(ctx, raw)
	case "login_wait":
		return s.loginWait(ctx, raw)
	case "login_cancel":
		return s.loginCancel(raw)
	case "logout":
		return s.logout(ctx, raw)
	case "chats":
		return s.chats(ctx, raw)
	case "chat":
		return s.chat(ctx, raw)
	case "members":
		return s.members(ctx, raw)
	case "history":
		return s.history(ctx, raw)
	case "older":
		return s.older(ctx, raw)
	case "event":
		return s.event(ctx, raw)
	case "search":
		return s.search(ctx, raw)
	case "send":
		return s.send(ctx, raw)
	case "send_media":
		return s.sendMedia(ctx, raw)
	case "send_album":
		return s.sendAlbum(ctx, raw)
	case "cancel":
		return s.cancel(ctx, raw)
	case "retry":
		return s.retry(ctx, raw)
	case "edit":
		return s.edit(ctx, raw)
	case "react":
		return s.react(ctx, raw)
	case "redact":
		return s.redact(ctx, raw)
	case "read":
		return s.read(ctx, raw)
	case "typing":
		return s.typing(ctx, raw)
	case "media":
		return s.media(ctx, raw)
	case "takes":
		return s.takes(ctx, raw)
	case "people":
		return s.people(ctx, raw)
	case "search_people":
		return s.searchPeople(ctx, raw)
	case "start_chat":
		return s.startChat(ctx, raw)
	case "create_group":
		return s.createGroup(ctx, raw)
	case "forward":
		return s.forward(ctx, raw)
	case "block":
		return s.block(ctx, raw)
	case "mute":
		return s.mute(ctx, raw)
	case "tag":
		return s.tag(ctx, raw)
	case "mark_unread":
		return s.markUnread(ctx, raw)
	case "star":
		return s.star(ctx, raw)
	case "delete_for_me":
		return s.deleteForMe(ctx, raw)
	case "played":
		return s.played(ctx, raw)
	case "session":
		return s.session(ctx, raw)
	case "presence":
		return s.presenceSubscribe(ctx, raw)
	case "demo_crash":
		// (what the app does when the bridge dies under it, to be tried)
		if s.Networks["demo"] != nil {
			go panic("demo crash")
			return nil, nil
		}
	}
	return nil, errf("no_method", "no method %q", method)
}

type flowInfo struct {
	ID          string       `json:"id"`
	Name        l10n.Message `json:"name"`
	Description l10n.Message `json:"description"`
}

type networkInfo struct {
	Name    string      `json:"name"`
	Display string      `json:"display"`
	Flows   []flowInfo  `json:"flows"`
	Logins  []LoginInfo `json:"logins"`
	Me      string      `json:"me"`
	// it did not start: why, and whether its database is a newer version's
	Failed      string `json:"failed,omitempty"`
	FailedNewer bool   `json:"failed_newer,omitempty"`
}

func (s *Server) hello() any {
	nets := make([]networkInfo, 0, len(s.Order))
	for _, name := range s.Order {
		n := s.Networks[name]
		if n.Failed != "" {
			nets = append(nets, networkInfo{Name: n.Name, Display: n.Display, Flows: []flowInfo{}, Logins: []LoginInfo{},
				Failed: n.Failed, FailedNewer: n.FailedNewer})
			continue
		}
		ni := networkInfo{Name: n.Name, Display: n.Display, Logins: n.Logins(), Me: string(n.MX.MeMXID())}
		for _, f := range n.Conn.GetLoginFlows() {
			ni.Flows = append(ni.Flows, flowInfo{ID: f.ID, Name: f.Name, Description: f.Description})
		}
		if ni.Logins == nil {
			ni.Logins = []LoginInfo{}
		}
		nets = append(nets, ni)
	}
	return map[string]any{"version": s.Version, "api": APIRevision, "networks": nets}
}

// APIRevision: raised when the app needs something new from the bridge; the
// two come in one package, and the app says when they do not match. 2: logins carry the account's picture, events say
// what the connector couldn't show. 3: WhatsApp's stars, deleting for me,
// played receipts, presence and the app's session. 4: retry. 5: send_album,
// cancel. 6: events say their seq.
const APIRevision = 6

// ---- login ----

// the step as the connector made it: its texts are l10n.Message objects
// ({key, text, params}), which the app translates
type loginReply struct {
	Process string              `json:"process"`
	Step    *bridgev2.LoginStep `json:"step"`
}

func (s *Server) putLogin(ctx context.Context, run *loginRun) (string, error) {
	s.loginMu.Lock()
	defer s.loginMu.Unlock()
	if err := ctx.Err(); err != nil {
		return "", err
	}
	if s.logins == nil {
		s.logins = map[string]*loginRun{}
	}
	s.nextID++
	key := strconv.Itoa(s.nextID)
	s.logins[key] = run
	return key, nil
}

func (s *Server) getLogin(key string) (*loginRun, error) {
	s.loginMu.Lock()
	defer s.loginMu.Unlock()
	run := s.logins[key]
	if run == nil {
		return nil, errf("no_login", "no login process %q", key)
	}
	return run, nil
}

func (s *Server) dropLogin(key string) {
	s.loginMu.Lock()
	defer s.loginMu.Unlock()
	delete(s.logins, key)
}

func (s *Server) stepDone(ctx context.Context, key string, run *loginRun, step *bridgev2.LoginStep, err error) (any, error) {
	if err != nil {
		return nil, err
	}
	run.mu.Lock()
	if run.cancelled {
		run.busy = false
		run.mu.Unlock()
		return nil, errf("login_cancelled", "login process was cancelled")
	}
	run.step = step
	run.busy = false
	run.mu.Unlock()
	if step != nil && step.Type == bridgev2.LoginStepTypeComplete {
		if run.baseCancel != nil {
			run.baseCancel()
		}
		s.dropLogin(key)
		s.Notify(mx.Update{"update": "logins", "network": run.net.Name, "logins": run.net.Logins()})
	}
	return loginReply{Process: key, Step: step}, nil
}

func (s *Server) loginStart(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Flow    string `json:"flow"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	lctx, baseCancel := context.WithCancel(ctx)
	proc, err := n.Conn.CreateLogin(n.Log.WithContext(lctx), n.User, p.Flow)
	if err != nil {
		baseCancel()
		return nil, err
	}
	proc = lastingLogin(proc)
	run := &loginRun{net: n, proc: proc, ctx: lctx, baseCancel: baseCancel}
	key, err := s.putLogin(ctx, run)
	if err != nil {
		proc.Cancel()
		baseCancel()
		return nil, err
	}
	var step *bridgev2.LoginStep
	if wp, ok := proc.(bridgev2.LoginProcessWithParams); ok {
		step, err = wp.StartWithParams(lctx, bridgev2.LoginStartParams{})
	} else {
		step, err = proc.Start(lctx)
	}
	if err != nil {
		s.dropLogin(key)
		proc.Cancel()
		baseCancel()
	}
	return s.stepDone(lctx, key, run, step, err)
}

func (s *Server) loginSubmit(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Process string            `json:"process"`
		Input   map[string]string `json:"input"`
	}](raw)
	if err != nil {
		return nil, err
	}
	run, err := s.getLogin(p.Process)
	if err != nil {
		return nil, err
	}
	lctx := run.net.Log.WithContext(run.ctx)
	run.mu.Lock()
	if run.cancelled {
		run.mu.Unlock()
		return nil, errf("login_cancelled", "login process was cancelled")
	}
	if run.waiting || run.busy {
		run.mu.Unlock()
		return nil, errf("login_busy", "login process already has an operation in progress")
	}
	if run.step == nil {
		run.mu.Unlock()
		return nil, errf("bad_step", "login process has no active step")
	}
	stepType := run.step.Type
	run.busy = true
	run.mu.Unlock()

	var step *bridgev2.LoginStep
	switch stepType {
	case bridgev2.LoginStepTypeUserInput:
		ui, ok := run.proc.(bridgev2.LoginProcessUserInput)
		if !ok {
			run.mu.Lock()
			run.busy = false
			run.mu.Unlock()
			return nil, errf("bad_step", "this login takes no input")
		}
		step, err = ui.SubmitUserInput(lctx, p.Input)
	case bridgev2.LoginStepTypeCookies:
		ck, ok := run.proc.(bridgev2.LoginProcessCookies)
		if !ok {
			run.mu.Lock()
			run.busy = false
			run.mu.Unlock()
			return nil, errf("bad_step", "this login takes no cookies")
		}
		step, err = ck.SubmitCookies(lctx, p.Input)
	default:
		run.mu.Lock()
		run.busy = false
		run.mu.Unlock()
		return nil, errf("bad_step", "step %s takes no input", stepType)
	}
	if err != nil {
		run.mu.Lock()
		run.busy = false
		run.mu.Unlock()
	}
	return s.stepDone(lctx, p.Process, run, step, err)
}

func (s *Server) loginWait(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Process string `json:"process"`
	}](raw)
	if err != nil {
		return nil, err
	}
	run, err := s.getLogin(p.Process)
	if err != nil {
		return nil, err
	}
	dw, ok := run.proc.(bridgev2.LoginProcessDisplayAndWait)
	if !ok {
		return nil, errf("bad_step", "this login has nothing to wait for")
	}
	wctx, cancel := context.WithCancelCause(run.net.Log.WithContext(run.ctx))
	run.mu.Lock()
	if run.cancelled || run.waiting || run.busy {
		run.mu.Unlock()
		cancel(nil)
		return nil, errf("login_busy", "login process is already waiting or cancelled")
	}
	run.waiting = true
	run.cancel = func() { cancel(bridgev2.ErrLoginStepCancelled) }
	run.mu.Unlock()
	step, err := dw.Wait(wctx)
	cancel(nil)
	run.mu.Lock()
	run.waiting = false
	run.cancel = nil
	if err != nil {
		run.busy = false
	} else {
		run.busy = true
	}
	run.mu.Unlock()
	return s.stepDone(wctx, p.Process, run, step, err)
}

func (s *Server) loginCancel(raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Process string `json:"process"`
	}](raw)
	if err != nil {
		return nil, err
	}
	run, err := s.getLogin(p.Process)
	if err != nil {
		return nil, nil
	}
	run.mu.Lock()
	if run.cancelled {
		run.mu.Unlock()
		return nil, nil
	}
	run.cancelled = true
	cancel := run.cancel
	run.mu.Unlock()
	if cancel != nil {
		cancel()
	}
	if run.baseCancel != nil {
		run.baseCancel()
	}
	run.proc.Cancel()
	s.dropLogin(p.Process)
	return nil, nil
}

func (s *Server) logout(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Login   string `json:"login"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	l := n.Bridge.GetCachedUserLoginByID(networkid.UserLoginID(p.Login))
	if l == nil {
		return nil, errf("no_login", "no login %q", p.Login)
	}
	l.Logout(n.Log.WithContext(context.Background()))
	s.Notify(mx.Update{"update": "logins", "network": n.Name, "logins": n.Logins()})
	return nil, nil
}

// ---- reading ----

type roomParams struct {
	Network string `json:"network"`
	Room    string `json:"room"`
}

func (s *Server) chats(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[netParams](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	rooms, err := n.Store.Rooms(ctx)
	if err != nil {
		return nil, err
	}
	rows := make([]*mx.RoomRow, 0, len(rooms))
	for _, r := range rooms {
		rows = append(rows, n.MX.RoomRow(ctx, r))
	}
	return map[string]any{"chats": rows}, nil
}

func (s *Server) chat(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[roomParams](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	r, err := n.Store.Room(ctx, p.Room)
	if err != nil {
		return nil, err
	} else if r == nil {
		return nil, errf("no_room", "no room %q", p.Room)
	}
	return map[string]any{"chat": n.MX.RoomRow(ctx, r)}, nil
}

func (s *Server) members(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[roomParams](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	list, err := n.Store.Members(ctx, p.Room)
	if err != nil {
		return nil, err
	}
	return map[string]any{"members": list}, nil
}

func (s *Server) history(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Before  string `json:"before"` // event id; empty: the newest
		Limit   int    `json:"limit"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	if p.Limit <= 0 || p.Limit > 500 {
		p.Limit = 50
	}
	var ts, seq int64
	if p.Before != "" {
		if e, _ := n.Store.Event(ctx, p.Before); e != nil {
			ts, seq = e.TS, e.Seq
		}
	}
	list, err := n.Store.History(ctx, p.Room, ts, seq, p.Limit)
	if err != nil {
		return nil, err
	}
	rows := make([]*mx.EventRow, 0, len(list))
	for _, e := range list {
		rows = append(rows, n.MX.EventRow(ctx, e))
	}
	return map[string]any{"events": rows, "more": len(list) == p.Limit}, nil
}

func (s *Server) event(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Event   string `json:"event"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	e, err := n.Store.Event(ctx, p.Event)
	if err != nil {
		return nil, err
	} else if e == nil {
		return nil, errf("no_event", "no event %q", p.Event)
	}
	return map[string]any{"event": n.MX.EventRow(ctx, e)}, nil
}

func (s *Server) search(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Text    string `json:"text"`
		Limit   int    `json:"limit"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	if p.Limit <= 0 || p.Limit > 500 {
		p.Limit = 100
	}
	list, err := n.Store.Search(ctx, p.Room, p.Text, p.Limit)
	if err != nil {
		return nil, err
	}
	rows := make([]*mx.EventRow, 0, len(list))
	for _, e := range list {
		rows = append(rows, n.MX.EventRow(ctx, e))
	}
	return map[string]any{"events": rows}, nil
}

func (s *Server) media(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		URI     string `json:"uri"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	path, err := n.MX.MediaPath(ctx, p.URI)
	if err != nil {
		return nil, errf("no_media", "%v", err)
	}
	m, _ := n.Store.Media(ctx, p.URI)
	return map[string]any{"path": path, "mime": m.Mime, "name": m.Name, "size": m.Size}, nil
}

// ---- writing ----

func (s *Server) send(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Text    string `json:"text"`
		HTML    string `json:"html"`
		ReplyTo string `json:"reply_to"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	evtID, err := n.MX.SendText(ctx, p.Room, p.Text, p.HTML, p.ReplyTo)
	if err != nil {
		return nil, err
	}
	return map[string]any{"event": string(evtID)}, nil
}

func (s *Server) sendMedia(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network  string `json:"network"`
		Room     string `json:"room"`
		Path     string `json:"path"`
		Mime     string `json:"mime"`
		Kind     string `json:"kind"`
		Caption  string `json:"caption"`
		Width    int    `json:"width"`
		Height   int    `json:"height"`
		Duration int    `json:"duration_ms"`
		Waveform []int  `json:"waveform"`
		ReplyTo  string `json:"reply_to"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	evtID, err := n.MX.SendMedia(ctx, p.Room, mx.MediaInfo{Path: p.Path, Mime: p.Mime, Kind: p.Kind, Caption: p.Caption,
		Width: p.Width, Height: p.Height, Duration: p.Duration, Waveform: p.Waveform, ReplyTo: p.ReplyTo})
	if err != nil {
		return nil, err
	}
	return map[string]any{"event": string(evtID)}, nil
}

// sendAlbum: photos and videos sent together; the caption and the reply are
// the first one's
func (s *Server) sendAlbum(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Caption string `json:"caption"`
		ReplyTo string `json:"reply_to"`
		Files   []struct {
			Path   string `json:"path"`
			Mime   string `json:"mime"`
			Kind   string `json:"kind"`
			Width  int    `json:"width"`
			Height int    `json:"height"`
		} `json:"files"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	files := make([]mx.MediaInfo, len(p.Files))
	for i, f := range p.Files {
		files[i] = mx.MediaInfo{Path: f.Path, Mime: f.Mime, Kind: f.Kind, Width: f.Width, Height: f.Height}
	}
	if len(files) == 0 {
		return nil, errf("bad_params", "no files")
	}
	files[0].Caption, files[0].ReplyTo = p.Caption, p.ReplyTo
	ids, err := n.MX.SendAlbum(ctx, p.Room, files)
	if err != nil {
		return nil, err
	}
	return map[string]any{"events": ids}, nil
}

// cancel: a message that has not gone out (yet) is taken back
func (s *Server) cancel(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Event   string `json:"event"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	res, err := n.MX.Cancel(ctx, p.Event)
	if err != nil {
		return nil, err
	} else if res == mx.TooLate {
		return nil, errf("rejected", "the message has already gone out")
	}
	return map[string]any{"later": res == mx.CancelsLater}, nil
}

// retry: messages that did not go out, once more
func (s *Server) retry(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string   `json:"network"`
		Events  []string `json:"events"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	count, err := n.MX.Retry(ctx, p.Events)
	if err != nil {
		return nil, err
	}
	return map[string]any{"count": count}, nil
}

func (s *Server) edit(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Event   string `json:"event"`
		Text    string `json:"text"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	evtID, err := n.MX.Edit(ctx, p.Room, p.Event, p.Text)
	if err != nil {
		return nil, err
	}
	return map[string]any{"event": string(evtID)}, nil
}

func (s *Server) react(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Event   string `json:"event"`
		Key     string `json:"key"`
		Remove  bool   `json:"remove"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	if p.Remove {
		return nil, n.MX.Unreact(ctx, p.Room, p.Event, p.Key)
	}
	if old, _ := n.Store.MyReaction(ctx, p.Event, string(n.MX.MeMXID()), p.Key); old != "" {
		return map[string]any{"event": old}, nil
	}
	evtID, err := n.MX.React(ctx, p.Room, p.Event, p.Key)
	if err != nil {
		return nil, err
	}
	return map[string]any{"event": string(evtID)}, nil
}

func (s *Server) redact(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Event   string `json:"event"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	return nil, n.MX.Redact(ctx, p.Room, p.Event)
}

func (s *Server) read(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Event   string `json:"event"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	if p.Event == "" {
		if last, _ := n.Store.LastMessage(ctx, p.Room); last != nil {
			p.Event = last.ID
		} else {
			return nil, nil
		}
	}
	return nil, n.MX.MarkReadUpTo(ctx, p.Room, p.Event)
}

func (s *Server) typing(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Typing  bool   `json:"typing"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	n.MX.Typing(ctx, p.Room, p.Typing)
	return nil, nil
}

// forward: a message again, into one room or more
func (s *Server) forward(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string   `json:"network"`
		Event   string   `json:"event"`
		Rooms   []string `json:"rooms"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	events := make([]string, 0, len(p.Rooms))
	for _, room := range p.Rooms {
		evtID, err := n.MX.Forward(ctx, p.Event, room)
		if err != nil {
			return nil, err
		}
		events = append(events, string(evtID))
	}
	return map[string]any{"events": events}, nil
}

// mute: until (ms since the epoch), -1 for good, 0 to unmute
func (s *Server) mute(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Until   int64  `json:"until"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	return map[string]any{}, n.MX.SetAccountData(ctx, p.Room, event.AccountDataBeeperMute,
		&event.BeeperMuteEventContent{MutedUntil: p.Until})
}

// tag: one of the room's tags on or off (m.favourite: pinned,
// m.lowpriority: archived), the others kept
func (s *Server) tag(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Tag     string `json:"tag"`
		On      bool   `json:"on"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	r, err := n.Store.Room(ctx, p.Room)
	if err != nil {
		return nil, err
	} else if r == nil {
		return nil, errf("not_found", "no such room %s", p.Room)
	}
	tags := event.TagEventContent{Tags: event.Tags{}}
	for _, t := range strings.Split(r.Tags, ",") {
		if t != "" {
			tags.Tags[event.RoomTag(t)] = event.TagMetadata{}
		}
	}
	if p.On {
		tags.Tags[event.RoomTag(p.Tag)] = event.TagMetadata{}
	} else {
		delete(tags.Tags, event.RoomTag(p.Tag))
	}
	return map[string]any{}, n.MX.SetAccountData(ctx, p.Room, event.AccountDataRoomTags, &tags)
}

func (s *Server) markUnread(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
		Unread  bool   `json:"unread"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	return map[string]any{}, n.MX.SetAccountData(ctx, p.Room, event.AccountDataMarkedUnread,
		&event.MarkedUnreadEventContent{Unread: p.Unread})
}
