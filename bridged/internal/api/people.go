package api

import (
	"context"
	"encoding/json"
	"regexp"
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
	var results []*provisionutil.RespResolveIdentifier
	if _, ok := login.Client.(bridgev2.UserSearchingNetworkAPI); ok {
		resp, err := provisionutil.SearchUsers(ctx, login, p.Query)
		if err != nil {
			return nil, err
		}
		results = resp.Results
	} else if _, ok = login.Client.(bridgev2.ContactListingNetworkAPI); ok {
		// (Signal has no search, only the phone's contacts and the lookup below)
		resp, err := provisionutil.GetContactList(ctx, login)
		if err != nil {
			return nil, err
		}
		if words := strings.Fields(fold(p.Query)); len(words) > 0 {
			for _, r := range resp.Contacts {
				if r != nil && matches(r.Name, words) {
					results = append(results, r)
				}
			}
		}
	} else {
		return map[string]any{"people": []person{}, "unsupported": true}, nil
	}
	dms, _ := n.MX.Store.DMRooms(ctx)
	out := []person{}
	for _, r := range results {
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
	// a phone number or a username nobody in the list has: the network's own
	// lookup (WhatsApp: is it on WhatsApp, and who)
	phone := phoneNumber(p.Query)
	if phone == "" && login.Bridge.Network.GetCapabilities().Provisioning.ResolveIdentifier.LookupUsername {
		phone = username(p.Query)
	}
	if phone != "" && len(out) == 0 {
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

// username: the query as a username that has a number after a dot, as Signal's
// do (name.01), or "". Others are left to the network's search: a word is a
// name far more often
var usernameForm = regexp.MustCompile(`^@?[A-Za-z0-9_]{3,32}\.[0-9]{2,9}$`)

func username(q string) string {
	if q = strings.TrimSpace(q); usernameForm.MatchString(q) {
		return strings.TrimPrefix(q, "@")
	}
	return ""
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
		// (Signal)
		"name_required": spec.Name.Allowed && spec.Name.Required,
		"name_max":      spec.Name.MaxLength,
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
		// someone found by a phone number or a username (search_people gives
		// that as their id): the network's own id for them
		if phoneNumber(u) != "" || username(u) != "" {
			r, err := provisionutil.ResolveIdentifier(ctx, login, u, false)
			if err != nil {
				return nil, err
			}
			if r == nil || r.ID == "" {
				return nil, errf("no_person", "%s doesn't know %s", n.Display, u)
			}
			u = string(r.ID)
		}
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
