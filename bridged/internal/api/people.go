package api

import (
	"context"
	"encoding/json"
	"sort"
	"strings"

	"golang.org/x/text/unicode/norm"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/bridgev2/provisionutil"
	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"
)

// person: someone a new chat can be started with
type person struct {
	ID         string `json:"id"` // the network's user id
	MXID       string `json:"mxid"`
	Name       string `json:"name"`
	AvatarPath string `json:"avatar_path,omitempty"`
	Room       string `json:"room,omitempty"` // the existing direct chat, if any
}

// isMe: the user's own account, which also has a ghost
func isMe(ctx context.Context, login *bridgev2.UserLogin, user networkid.UserID) bool {
	return login != nil && login.Client != nil && login.Client.IsThisUser(ctx, user)
}

func (n *Network) defaultLogin() (*bridgev2.UserLogin, error) {
	logins := n.User.GetUserLogins()
	if len(logins) == 0 {
		return nil, errf("not_logged_in", "not logged in to %s", n.Display)
	}
	return logins[0], nil
}

// fold: lower case without accents, for matching names
func fold(s string) string {
	var b strings.Builder
	for _, r := range norm.NFKD.String(strings.ToLower(s)) {
		switch {
		case r >= 0x300 && r <= 0x36f:
		case r == 'ł':
			b.WriteRune('l')
		default:
			b.WriteRune(r)
		}
	}
	return b.String()
}

func matches(name string, words []string) bool {
	f := fold(name)
	for _, w := range words {
		if !strings.Contains(f, w) {
			return false
		}
	}
	return true
}

// people: everyone the daemon already knows (from the chats), filtered by query
func (s *Server) people(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Query   string `json:"query"`
		Limit   int    `json:"limit"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	if p.Limit <= 0 {
		p.Limit = 200
	}
	known, err := n.MX.Store.People(ctx, "@g_")
	if err != nil {
		return nil, err
	}
	login, _ := n.defaultLogin()
	dms, _ := n.MX.Store.DMRooms(ctx)
	words := strings.Fields(fold(p.Query))
	out := []person{}
	for _, k := range known {
		remote, ok := n.MX.ParseGhostMXID(id.UserID(k.UserID))
		if !ok || !matches(k.Name, words) || isMe(ctx, login, remote) {
			continue
		}
		out = append(out, person{ID: string(remote), MXID: k.UserID, Name: k.Name,
			AvatarPath: n.MX.LocalPath(ctx, k.Avatar), Room: dms[k.UserID]})
	}
	// people with a chat first, then by name
	sort.SliceStable(out, func(i, j int) bool {
		if (out[i].Room != "") != (out[j].Room != "") {
			return out[i].Room != ""
		}
		return fold(out[i].Name) < fold(out[j].Name)
	})
	if len(out) > p.Limit {
		out = out[:p.Limit]
	}
	return map[string]any{"people": out, "group": groupCaps(login)}, nil
}

// search_people: the network's own user search (Messenger: Facebook's)
func (s *Server) searchPeople(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Query   string `json:"query"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	login, err := n.defaultLogin()
	if err != nil {
		return nil, err
	}
	if _, ok := login.Client.(bridgev2.UserSearchingNetworkAPI); !ok {
		return map[string]any{"people": []person{}, "unsupported": true}, nil
	}
	resp, err := provisionutil.SearchUsers(ctx, login, p.Query)
	if err != nil {
		return nil, err
	}
	dms, _ := n.MX.Store.DMRooms(ctx)
	out := []person{}
	for _, r := range resp.Results {
		if r == nil || r.ID == "" || isMe(ctx, login, r.ID) {
			continue
		}
		mxid := string(r.MXID)
		if mxid == "" {
			mxid = string(n.MX.FormatGhostMXID(r.ID))
		}
		room := string(r.DMRoomID)
		if room == "" {
			room = dms[mxid]
		}
		out = append(out, person{ID: string(r.ID), MXID: mxid, Name: r.Name,
			AvatarPath: n.MX.LocalPath(ctx, string(r.AvatarURL)), Room: room})
	}
	// a phone number nobody in the list has: the network's own lookup
	// (WhatsApp: is it on WhatsApp, and who)
	if phone := phoneNumber(p.Query); phone != "" && len(out) == 0 {
		if r, err := provisionutil.ResolveIdentifier(ctx, login, phone, false); err == nil && r != nil && r.ID != "" {
			mxid := string(r.MXID)
			if mxid == "" {
				mxid = string(n.MX.FormatGhostMXID(r.ID))
			}
			name := r.Name
			if name == "" {
				name = phone
			}
			out = append(out, person{ID: phone, MXID: mxid, Name: name,
				AvatarPath: n.MX.LocalPath(ctx, string(r.AvatarURL)), Room: dms[mxid]})
		}
	}
	return map[string]any{"people": out}, nil
}

// phoneNumber: the query as an international number (+ and digits), or ""
func phoneNumber(q string) string {
	var b strings.Builder
	for i, r := range strings.TrimSpace(q) {
		switch {
		case r >= '0' && r <= '9':
			b.WriteRune(r)
		case r == '+' && i == 0:
			b.WriteRune(r)
		case r == ' ' || r == '-' || r == '(' || r == ')' || r == '.':
		default:
			return ""
		}
	}
	s := b.String()
	if !strings.HasPrefix(s, "+") || len(s) < 8 {
		return ""
	}
	return s
}

// start_chat: the direct chat with a person, made if there's none yet
func (s *Server) startChat(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		User    string `json:"user"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	login, err := n.defaultLogin()
	if err != nil {
		return nil, err
	}
	resp, err := provisionutil.ResolveIdentifier(ctx, login, p.User, true)
	if err != nil {
		return nil, err
	}
	if resp == nil || resp.DMRoomID == "" {
		return nil, errf("no_chat", "%s didn't open a chat with that person", n.Display)
	}
	return map[string]any{"room": string(resp.DMRoomID)}, nil
}

// groupCaps: how many people a new group needs, and if it can be named
func groupCaps(login *bridgev2.UserLogin) map[string]any {
	if login == nil {
		return nil
	}
	if _, ok := login.Client.(bridgev2.GroupCreatingNetworkAPI); !ok {
		return nil
	}
	spec, ok := login.Bridge.Network.GetCapabilities().Provisioning.GroupCreation["group"]
	if !ok {
		return nil
	}
	_, renames := login.Client.(bridgev2.RoomNameHandlingNetworkAPI)
	return map[string]any{
		"min":  spec.Participants.MinLength,
		"max":  spec.Participants.MaxLength,
		"name": spec.Name.Allowed || renames,
	}
}

// create_group: a group with the given people (network user ids) and an optional name
func (s *Server) createGroup(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string   `json:"network"`
		Users   []string `json:"users"`
		Name    string   `json:"name"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	login, err := n.defaultLogin()
	if err != nil {
		return nil, err
	}
	spec := login.Bridge.Network.GetCapabilities().Provisioning.GroupCreation["group"]
	params := &bridgev2.GroupCreateParams{Type: "group"}
	for _, u := range p.Users {
		params.Participants = append(params.Participants, networkid.UserID(u))
	}
	name := strings.TrimSpace(p.Name)
	if name != "" && spec.Name.Allowed {
		params.Name = &event.RoomNameEventContent{Name: name}
	}
	resp, err := provisionutil.CreateGroup(ctx, login, params)
	if err != nil {
		return nil, err
	}
	if resp.MXID == "" {
		return nil, errf("no_chat", "%s didn't make the group", n.Display)
	}
	if name != "" && !spec.Name.Allowed {
		// named after it's made
		if err := n.MX.SetRoomName(ctx, resp.MXID, name); err != nil {
			s.Log.Warn().Err(err).Msg("Couldn't name the new group")
		}
	}
	return map[string]any{"room": string(resp.MXID)}, nil
}
