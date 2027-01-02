// Package demo: a made-up network for testing the daemon and the app without
// an account anywhere. Logging in asks for a name; three chats appear with
// some history; whatever you send gets an answer, gets read, and reactions
// and receipts flow back. Only with --demo (KMESSAGING_BRIDGED_DEMO=1).
package demo

import (
	"bytes"
	"context"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"os"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"go.mau.fi/util/configupgrade"
	"go.mau.fi/util/l10n"
	"go.mau.fi/util/ptr"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/bridgev2/simplevent"
	"maunium.net/go/mautrix/bridgev2/status"
	"maunium.net/go/mautrix/event"
)

type Connector struct {
	br *bridgev2.Bridge
}

var _ bridgev2.NetworkConnector = (*Connector)(nil)

func (c *Connector) Init(br *bridgev2.Bridge)           { c.br = br }
func (c *Connector) Start(ctx context.Context) error    { return nil }
func (c *Connector) GetDBMetaTypes() database.MetaTypes { return database.MetaTypes{} }
func (c *Connector) GetBridgeInfoVersion() (int, int)   { return 1, 1 }
func (c *Connector) GetCapabilities() *bridgev2.NetworkGeneralCapabilities {
	// groups as on Messenger: two people or more, named afterwards
	return &bridgev2.NetworkGeneralCapabilities{Provisioning: bridgev2.ProvisioningCapabilities{
		GroupCreation: map[string]bridgev2.GroupTypeCapabilities{"group": {
			TypeDescription: "a group",
			Participants:    bridgev2.GroupFieldCapability{Allowed: true, Required: true, MinLength: 2, MaxLength: 50},
		}},
	}}
}
func (c *Connector) GetConfig() (string, any, configupgrade.Upgrader) { return "", nil, nil }

func (c *Connector) GetName() bridgev2.BridgeName {
	return bridgev2.BridgeName{DisplayName: "Demo", NetworkURL: "https://example.org", NetworkID: "demo",
		BeeperBridgeType: "kmessaging-demo"}
}

func (c *Connector) GetLoginFlows() []bridgev2.LoginFlow {
	return []bridgev2.LoginFlow{{Name: l10n.Unlocalized("Demo account"), Description: l10n.Unlocalized("Log in with any name"), ID: "name"},
		{Name: l10n.Unlocalized("Demo code"), Description: l10n.Unlocalized("A code that changes after a while, then in"), ID: "code"}}
}

func (c *Connector) CreateLogin(ctx context.Context, user *bridgev2.User, flowID string) (bridgev2.LoginProcess, error) {
	if flowID == "code" {
		return &codeLogin{login: login{c: c, user: user}, gone: make(chan struct{})}, nil
	} else if flowID != "name" {
		return nil, bridgev2.ErrInvalidLoginFlowID
	}
	return &login{c: c, user: user}, nil
}

func (c *Connector) LoadUserLogin(ctx context.Context, l *bridgev2.UserLogin) error {
	l.Client = &client{c: c, login: l, sent: map[networkid.MessageID]bool{}}
	return nil
}

// ---- login: a name, then a PIN asked for when the account is already
// there, as Messenger asks for its history's ----

type login struct {
	c        *Connector
	user     *bridgev2.User
	complete *bridgev2.LoginStep
}

func (l *login) Cancel() {}

func (l *login) Start(ctx context.Context) (*bridgev2.LoginStep, error) {
	return &bridgev2.LoginStep{
		Type:         bridgev2.LoginStepTypeUserInput,
		StepID:       "demo.name",
		Instructions: l10n.Unlocalized("Pick a name for the demo account."),
		UserInputParams: &bridgev2.LoginUserInputParams{Fields: []bridgev2.LoginInputDataField{
			{Type: bridgev2.LoginInputFieldTypeUsername, ID: "name", Name: l10n.Unlocalized("Name")},
			// a select, as Messenger's "Choose how to finish signing in" has
			{Type: bridgev2.LoginInputFieldTypeSelect, ID: "style", Name: l10n.Unlocalized("Account style"),
				Options: bridgev2.UnlocalizedOptions("Classic", "Modern")},
		}},
	}, nil
}

func (l *login) SubmitUserInput(ctx context.Context, input map[string]string) (*bridgev2.LoginStep, error) {
	if l.complete != nil {
		return l.complete, nil
	}
	name := strings.TrimSpace(input["name"])
	if style := input["style"]; style != "" && style != "Classic" && style != "Modern" {
		return nil, fmt.Errorf("unknown style %q", style)
	}
	if name == "" {
		return nil, fmt.Errorf("a name is needed")
	}
	ul, err := l.user.NewLogin(ctx, &database.UserLogin{
		ID:         networkid.UserLoginID("demo-" + strings.ToLower(name)),
		RemoteName: name,
	}, &bridgev2.NewLoginParams{DeleteOnConflict: true})
	if err != nil {
		return nil, err
	}
	ul.RemoteProfile.Name = name
	go ul.Client.Connect(ul.Log.WithContext(context.Background()))
	l.complete = &bridgev2.LoginStep{
		Type:           bridgev2.LoginStepTypeComplete,
		StepID:         "demo.complete",
		Instructions:   l10n.Unlocalized("Logged in as " + name),
		CompleteParams: &bridgev2.LoginCompleteParams{UserLoginID: ul.ID, UserLogin: ul},
	}
	return &bridgev2.LoginStep{
		Type:         bridgev2.LoginStepTypeUserInput,
		StepID:       "demo.pin",
		Instructions: l10n.Unlocalized("Any PIN, or none."),
		UserInputParams: &bridgev2.LoginUserInputParams{Fields: []bridgev2.LoginInputDataField{
			{Type: bridgev2.LoginInputFieldTypePassword, ID: "pin", Name: l10n.Unlocalized("PIN"), Optional: true},
		}},
	}, nil
}

// codeLogin: a code to show, as WhatsApp's for its phone: another after a
// while, and logged in a while after that
type codeLogin struct {
	login
	shown int
	once  sync.Once
	gone  chan struct{}
}

func (l *codeLogin) Cancel() { l.once.Do(func() { close(l.gone) }) }

func (l *codeLogin) step() *bridgev2.LoginStep {
	l.shown++
	return &bridgev2.LoginStep{
		Type:         bridgev2.LoginStepTypeDisplayAndWait,
		StepID:       "demo.code",
		Instructions: l10n.Unlocalized("Type this code nowhere: it is a demo."),
		DisplayAndWaitParams: &bridgev2.LoginDisplayAndWaitParams{
			Type: bridgev2.LoginDisplayTypeCode, Data: fmt.Sprintf("DEMO-000%d", l.shown)},
	}
}

func (l *codeLogin) Start(ctx context.Context) (*bridgev2.LoginStep, error) { return l.step(), nil }

func (l *codeLogin) Wait(ctx context.Context) (*bridgev2.LoginStep, error) {
	select {
	case <-time.After(20 * time.Second):
	case <-l.gone:
		return nil, context.Canceled
	case <-ctx.Done():
		return nil, ctx.Err()
	}
	if l.shown < 2 {
		return l.step(), nil
	}
	if _, err := l.login.SubmitUserInput(ctx, map[string]string{"name": "Code"}); err != nil {
		return nil, err
	}
	return l.complete, nil
}

// ---- the made-up world ----

type person struct {
	id, name string
}

var people = []person{{"anna", "Anna Lee"}, {"marco", "Marco Rossi"}, {"yuki", "Yuki Tanaka"},
	{"sofia", "Sofia Novak"}}

type chat struct {
	id, name string
	dm       string // the other person of a DM
	members  []string
	history  []line
}

type line struct {
	from  string // "" = me
	text  string
	reply int  // 1 + the index of the line it answers (0: none)
	call  bool // a call log Meta's connector can't show (its notice)
}

var chats = []chat{
	{id: "anna", dm: "anna", members: []string{"anna"}, history: []line{
		{"anna", "Are we still on for the hike on Saturday?", 0, false},
		{"", "Yes! The forecast looks perfect ☀️", 0, false},
		{"anna", "Great, I'll bring the thermos ☕", 0, false},
		{"", "Perfect, see you at 8", 3, false},
	}},
	{id: "hike", name: "Weekend Hike 🏔️", members: []string{"anna", "marco", "yuki"}, history: []line{
		{"marco", "Who's driving on Saturday?", 0, false},
		{"yuki", "I can take three people 🚗", 0, false},
		{"", "Count me in!", 0, false},
		{"anna", "Me too, snacks are on me 🍫", 0, false},
	}},
	{id: "marco", dm: "marco", members: []string{"marco"}, history: []line{
		{"", "Sending you the photos from Saturday", 0, false},
		{"marco", "Thanks, they look great!", 0, false},
		{"", "", 0, true},
	}},
}

func chatByID(id networkid.PortalID) *chat {
	for i := range chats {
		if networkid.PortalID(chats[i].id) == id {
			return &chats[i]
		}
	}
	madeMu.Lock()
	g := made[string(id)]
	madeMu.Unlock()
	if g != nil {
		return g
	}
	// a new chat with someone (no history)
	if nameOf(string(id)) != string(id) {
		return &chat{id: string(id), dm: string(id), members: []string{string(id)}}
	}
	return nil
}

func nameOf(id string) string {
	for _, p := range people {
		if p.id == id {
			return p.name
		}
	}
	return id
}

type client struct {
	c     *Connector
	login *bridgev2.UserLogin

	mu   sync.Mutex
	sent map[networkid.MessageID]bool
	seq  int
	// chats of those who were blocked: nothing comes from them
	blocked map[networkid.PortalID]bool
}

var (
	_ bridgev2.NetworkAPI                    = (*client)(nil)
	_ bridgev2.UserBlockingNetworkAPI        = (*client)(nil)
	_ bridgev2.BackfillingNetworkAPI         = (*client)(nil)
	_ bridgev2.ReactionHandlingNetworkAPI    = (*client)(nil)
	_ bridgev2.ReadReceiptHandlingNetworkAPI = (*client)(nil)
	_ bridgev2.EditHandlingNetworkAPI        = (*client)(nil)
	_ bridgev2.RedactionHandlingNetworkAPI   = (*client)(nil)
	_ bridgev2.TypingHandlingNetworkAPI      = (*client)(nil)
	_ bridgev2.UserSearchingNetworkAPI       = (*client)(nil)
	_ bridgev2.GroupCreatingNetworkAPI       = (*client)(nil)
	_ bridgev2.RoomNameHandlingNetworkAPI    = (*client)(nil)
)

// groups made in this run
var (
	madeMu sync.Mutex
	made   = map[string]*chat{}
)

func (cl *client) CreateGroup(ctx context.Context, params *bridgev2.GroupCreateParams) (*bridgev2.CreateChatResponse, error) {
	g := &chat{id: fmt.Sprintf("group-%d", time.Now().UnixNano())}
	for _, p := range params.Participants {
		g.members = append(g.members, string(p))
	}
	madeMu.Lock()
	made[g.id] = g
	madeMu.Unlock()
	return &bridgev2.CreateChatResponse{PortalKey: cl.portalKey(g.id), PortalInfo: cl.chatInfo(g)}, nil
}

func (cl *client) HandleMatrixRoomName(ctx context.Context, msg *bridgev2.MatrixRoomName) (bool, error) {
	return true, nil
}

// ResolveIdentifier: a person by id, and with createChat the direct chat with them
func (cl *client) ResolveIdentifier(ctx context.Context, identifier string, createChat bool) (*bridgev2.ResolveIdentifierResponse, error) {
	name := nameOf(identifier)
	if name == identifier {
		return nil, fmt.Errorf("no one called %q", identifier)
	}
	ghost, err := cl.c.br.GetGhostByID(ctx, networkid.UserID(identifier))
	if err != nil {
		return nil, err
	}
	resp := &bridgev2.ResolveIdentifierResponse{Ghost: ghost, UserID: networkid.UserID(identifier),
		UserInfo: &bridgev2.UserInfo{Name: ptr.Ptr(name)}}
	if createChat {
		resp.Chat = &bridgev2.CreateChatResponse{PortalKey: cl.portalKey(identifier),
			PortalInfo: cl.chatInfo(chatByID(networkid.PortalID(identifier)))}
	}
	return resp, nil
}

// SearchUsers: the demo people whose name contains the query, after a pause like a real network's
func (cl *client) SearchUsers(ctx context.Context, query string) ([]*bridgev2.ResolveIdentifierResponse, error) {
	select {
	case <-time.After(1500 * time.Millisecond):
	case <-ctx.Done():
		return nil, ctx.Err()
	}
	var out []*bridgev2.ResolveIdentifierResponse
	for _, p := range people {
		if strings.Contains(strings.ToLower(p.name), strings.ToLower(query)) {
			r, err := cl.ResolveIdentifier(ctx, p.id, false)
			if err == nil {
				out = append(out, r)
			}
		}
	}
	return out, nil
}

// the user's own id is the login's, as on Meta's networks
func (cl *client) me() networkid.UserID { return networkid.UserID(cl.login.ID) }

// selfPicture: a made-up profile picture for the user's own ghost
func selfPicture() []byte {
	const n = 96
	img := image.NewRGBA(image.Rect(0, 0, n, n))
	for y := 0; y < n; y++ {
		for x := 0; x < n; x++ {
			img.Set(x, y, color.RGBA{uint8(40 + x), uint8(90 + y), 200, 255})
		}
	}
	var b bytes.Buffer
	_ = png.Encode(&b, img)
	return b.Bytes()
}

func (cl *client) portalKey(id string) networkid.PortalKey {
	return networkid.PortalKey{ID: networkid.PortalID(id), Receiver: cl.login.ID}
}

func (cl *client) sender(from string) bridgev2.EventSender {
	if from == "" {
		return bridgev2.EventSender{IsFromMe: true, SenderLogin: cl.login.ID, Sender: cl.me()}
	}
	return bridgev2.EventSender{Sender: networkid.UserID(from)}
}

var loggedOutOnce atomic.Bool

func (cl *client) Connect(ctx context.Context) {
	// once, as a network that removed the device: to see what the app says,
	// and that a new login mends it
	if os.Getenv("KMESSAGING_BRIDGED_DEMO_LOGGED_OUT") == "1" && !loggedOutOnce.Swap(true) {
		cl.login.BridgeState.Send(status.BridgeState{StateEvent: status.StateBadCredentials, Error: "demo-logged-out", Message: "Logged out"})
		return
	}
	cl.login.BridgeState.Send(status.BridgeState{StateEvent: status.StateConnected})
	// the user's own profile, as Meta's contact sync brings it (after the
	// login has connected, so RemoteProfile has no picture)
	if cl.login.RemoteProfile.Name != cl.login.RemoteName {
		cl.login.RemoteProfile.Name = cl.login.RemoteName
	}
	if ghost, err := cl.c.br.GetGhostByID(ctx, cl.me()); err == nil {
		ghost.UpdateInfo(ctx, &bridgev2.UserInfo{Name: ptr.Ptr(cl.login.RemoteName), Avatar: &bridgev2.Avatar{
			ID: "demo-self", Get: func(ctx context.Context) ([]byte, error) { return selfPicture(), nil }}})
	}
	start := time.Now().Add(-2 * time.Hour)
	for i := range chats {
		ch := &chats[i]
		cl.login.QueueRemoteEvent(&simplevent.ChatResync{
			EventMeta: simplevent.EventMeta{
				Type:         bridgev2.RemoteEventChatResync,
				PortalKey:    cl.portalKey(ch.id),
				CreatePortal: true,
			},
			ChatInfo:        cl.chatInfo(ch),
			LatestMessageTS: start.Add(time.Duration(i+len(ch.history)) * time.Minute),
		})
	}
	// someone writes now and then
	go func() {
		t := time.NewTicker(90 * time.Second)
		defer t.Stop()
		n := 0
		for {
			select {
			case <-ctx.Done():
				return
			case <-t.C:
				n++
				cl.incoming("hike", "yuki", fmt.Sprintf("Weather check #%d: still clear skies", n), "")
			}
		}
	}()
}

func (cl *client) chatInfo(ch *chat) *bridgev2.ChatInfo {
	members := &bridgev2.ChatMemberList{IsFull: true, MemberMap: bridgev2.ChatMemberMap{}}
	members.MemberMap.Set(bridgev2.ChatMember{EventSender: cl.sender(""), Membership: event.MembershipJoin})
	for _, m := range ch.members {
		members.MemberMap.Set(bridgev2.ChatMember{EventSender: cl.sender(m), Membership: event.MembershipJoin,
			UserInfo: &bridgev2.UserInfo{Name: ptr.Ptr(nameOf(m))}})
	}
	info := &bridgev2.ChatInfo{Members: members, CanBackfill: true}
	if ch.dm != "" {
		info.Type = ptr.Ptr(database.RoomTypeDM)
		members.OtherUserID = networkid.UserID(ch.dm)
	} else {
		info.Name = ptr.Ptr(ch.name)
		info.Type = ptr.Ptr(database.RoomTypeDefault)
	}
	return info
}

func (cl *client) Disconnect()                      {}
func (cl *client) IsLoggedIn() bool                 { return true }
func (cl *client) LogoutRemote(ctx context.Context) {}

func (cl *client) IsThisUser(ctx context.Context, userID networkid.UserID) bool {
	return userID == cl.me()
}

func (cl *client) GetChatInfo(ctx context.Context, portal *bridgev2.Portal) (*bridgev2.ChatInfo, error) {
	ch := chatByID(portal.ID)
	if ch == nil {
		return nil, fmt.Errorf("no chat %s", portal.ID)
	}
	return cl.chatInfo(ch), nil
}

func (cl *client) GetUserInfo(ctx context.Context, ghost *bridgev2.Ghost) (*bridgev2.UserInfo, error) {
	return &bridgev2.UserInfo{Name: ptr.Ptr(nameOf(string(ghost.ID)))}, nil
}

func (cl *client) GetCapabilities(ctx context.Context, portal *bridgev2.Portal) *event.RoomFeatures {
	files := event.FileFeatureMap{
		event.MsgImage:    {MimeTypes: map[string]event.CapabilitySupportLevel{"image/*": event.CapLevelFullySupported}, Caption: event.CapLevelFullySupported},
		event.MsgFile:     {MimeTypes: map[string]event.CapabilitySupportLevel{"*/*": event.CapLevelFullySupported}, Caption: event.CapLevelFullySupported},
		event.CapMsgVoice: {MimeTypes: map[string]event.CapabilitySupportLevel{"audio/ogg": event.CapLevelFullySupported}},
	}
	// the group takes photos and videos but no files, and no more than 25 MB,
	// as Instagram does
	if portal != nil && portal.ID == "hike" {
		delete(files, event.MsgFile)
		files[event.MsgVideo] = &event.FileFeatures{MimeTypes: map[string]event.CapabilitySupportLevel{"video/mp4": event.CapLevelFullySupported}, MaxSize: 25 * 1000 * 1000}
	}
	return &event.RoomFeatures{
		Reply:               event.CapLevelFullySupported,
		Edit:                event.CapLevelFullySupported,
		Delete:              event.CapLevelFullySupported,
		Reaction:            event.CapLevelFullySupported,
		ReactionCount:       1,
		ReadReceipts:        true,
		TypingNotifications: true,
		File:                files,
		BlockUser:           portal != nil && portal.RoomType == database.RoomTypeDM,
	}
}

func text(body string) *bridgev2.ConvertedMessage {
	content := &event.MessageEventContent{MsgType: event.MsgText, Body: body}
	// a link gets a card, as Messenger sends one (com.beeper.linkpreviews)
	for _, w := range strings.Fields(body) {
		if strings.HasPrefix(w, "https://") || strings.HasPrefix(w, "http://") {
			content.BeeperLinkPreviews = []*event.BeeperLinkPreview{{MatchedURL: w, LinkPreview: event.LinkPreview{
				CanonicalURL: w, Title: "A page on " + strings.Split(strings.SplitN(w, "://", 2)[1], "/")[0],
				Description: "The demo network's card for this link", SiteName: "Demo"}}}
			break
		}
	}
	return &bridgev2.ConvertedMessage{Parts: []*bridgev2.ConvertedMessagePart{{
		Type: event.EventMessage, Content: content,
	}}}
}

// how much Anna's chat has before what is in it at first: more than is
// fetched unasked
const OlderMessages = 330

func (cl *client) fetchOlder(p bridgev2.FetchMessagesParams) *bridgev2.FetchMessagesResponse {
	left := OlderMessages
	if p.Cursor != "" {
		left, _ = strconv.Atoi(string(p.Cursor))
	}
	from := max(0, left-max(1, p.Count))
	resp := &bridgev2.FetchMessagesResponse{HasMore: from > 0, Cursor: networkid.PaginationCursor(strconv.Itoa(from)), MarkRead: true}
	// (the first of them a day before the rest, an hour between two)
	start := time.Now().Truncate(24 * time.Hour).Add(-time.Duration(OlderMessages+24) * time.Hour)
	for i := from; i < left; i++ {
		who := "anna"
		if i%3 == 0 {
			who = ""
		}
		body := fmt.Sprintf("Earlier message %d", i+1)
		if i == OlderMessages-1 {
			// the letters people dress their names up with
			body += ": 𝘐𝘵𝘢𝘭𝘪𝘤 𝙼𝚘𝚗𝚘 𝕭𝖔𝖑𝖉 𝒮𝒸𝓇𝒾𝓅𝓉 ꜱᴍᴀʟʟ Ⓒⓘⓡⓒⓛⓔ Ｗｉｄｅ"
		}
		resp.Messages = append(resp.Messages, &bridgev2.BackfillMessage{
			ConvertedMessage: text(body),
			Sender:           cl.sender(who),
			ID:               networkid.MessageID(fmt.Sprintf("anna-older%d", i)),
			Timestamp:        start.Add(time.Duration(i) * time.Hour),
		})
	}
	return resp
}

func (cl *client) FetchMessages(ctx context.Context, p bridgev2.FetchMessagesParams) (*bridgev2.FetchMessagesResponse, error) {
	ch := chatByID(p.Portal.ID)
	if ch != nil && ch.id == "anna" && !p.Forward {
		return cl.fetchOlder(p), nil
	}
	if ch == nil || p.AnchorMessage != nil {
		return &bridgev2.FetchMessagesResponse{HasMore: false, Forward: p.Forward}, nil
	}
	start := time.Now().Add(-2 * time.Hour)
	var msgs []*bridgev2.BackfillMessage
	for i, l := range ch.history {
		conv := text(l.text)
		if l.call {
			// what mautrix-meta makes of a call log in an encrypted chat
			conv = &bridgev2.ConvertedMessage{Parts: []*bridgev2.ConvertedMessagePart{{
				Type: event.EventMessage,
				Content: &event.MessageEventContent{MsgType: event.MsgNotice,
					Body: "Unsupported message\n\nPlease open in the Messenger app"},
				Extra: map[string]any{"fi.mau.meta.temporary_unsupported_type": "Armadillo ExtendedContentMessage"},
			}}}
		}
		if l.reply > 0 {
			conv.ReplyTo = &networkid.MessageOptionalPartID{MessageID: networkid.MessageID(fmt.Sprintf("%s-h%d", ch.id, l.reply-1))}
		}
		msgs = append(msgs, &bridgev2.BackfillMessage{
			ConvertedMessage: conv,
			Sender:           cl.sender(l.from),
			ID:               networkid.MessageID(fmt.Sprintf("%s-h%d", ch.id, i)),
			Timestamp:        start.Add(time.Duration(i) * time.Minute),
		})
	}
	// Marco's photos from Saturday: one message with five pictures, as
	// Messenger sends an album (a part each)
	if ch.id == "marco" {
		if conv := cl.album(ctx, p.Portal, 5); conv != nil {
			msgs = append(msgs, &bridgev2.BackfillMessage{
				ConvertedMessage: conv,
				Sender:           cl.sender("marco"),
				ID:               networkid.MessageID("marco-album"),
				Timestamp:        start.Add(time.Duration(len(ch.history)) * time.Minute),
			})
		}
	}
	return &bridgev2.FetchMessagesResponse{Messages: msgs, HasMore: false, Forward: p.Forward, MarkRead: true}, nil
}

// album: one message of n pictures (plain colours), a part each
func (cl *client) album(ctx context.Context, portal *bridgev2.Portal, n int) *bridgev2.ConvertedMessage {
	colours := []color.RGBA{{0x4c, 0xaf, 0x50, 0xff}, {0x21, 0x96, 0xf3, 0xff}, {0xff, 0x98, 0x00, 0xff},
		{0x9c, 0x27, 0xb0, 0xff}, {0xf4, 0x43, 0x36, 0xff}}
	conv := &bridgev2.ConvertedMessage{}
	for i := 0; i < n; i++ {
		img := image.NewRGBA(image.Rect(0, 0, 320, 240))
		for y := 0; y < 240; y++ {
			for x := 0; x < 320; x++ {
				img.Set(x, y, colours[i%len(colours)])
			}
		}
		var buf bytes.Buffer
		if png.Encode(&buf, img) != nil {
			return nil
		}
		name := fmt.Sprintf("saturday-%d.png", i+1)
		uri, file, err := portal.Bridge.Bot.UploadMedia(ctx, portal.MXID, buf.Bytes(), name, "image/png")
		if err != nil {
			return nil
		}
		conv.Parts = append(conv.Parts, &bridgev2.ConvertedMessagePart{
			ID:   networkid.PartID(fmt.Sprintf("attachment_%d", i)),
			Type: event.EventMessage,
			Content: &event.MessageEventContent{MsgType: event.MsgImage, Body: name, URL: uri, File: file,
				Info: &event.FileInfo{MimeType: "image/png", Width: 320, Height: 240, Size: buf.Len()}},
		})
	}
	return conv
}

func (cl *client) nextID() networkid.MessageID {
	cl.mu.Lock()
	defer cl.mu.Unlock()
	cl.seq++
	return networkid.MessageID(fmt.Sprintf("m%d-%d", time.Now().UnixNano(), cl.seq))
}

func (cl *client) HandleMatrixBlockUser(ctx context.Context, msg *bridgev2.MatrixBlockUser) error {
	cl.mu.Lock()
	defer cl.mu.Unlock()
	if cl.blocked == nil {
		cl.blocked = map[networkid.PortalID]bool{}
	}
	cl.blocked[msg.Portal.ID] = msg.Content.Block
	return nil
}

func (cl *client) incoming(chatID, from, body string, replyTo networkid.MessageID) {
	cl.mu.Lock()
	blocked := cl.blocked[cl.portalKey(chatID).ID]
	cl.mu.Unlock()
	if blocked {
		return
	}
	msg := text(body)
	if replyTo != "" {
		msg.ReplyTo = &networkid.MessageOptionalPartID{MessageID: replyTo}
	}
	cl.login.QueueRemoteEvent(&simplevent.PreConvertedMessage{
		EventMeta: simplevent.EventMeta{
			Type:      bridgev2.RemoteEventMessage,
			PortalKey: cl.portalKey(chatID),
			Sender:    cl.sender(from),
			Timestamp: time.Now(),
		},
		Data: msg,
		ID:   cl.nextID(),
	})
}

var failedOnce sync.Map

func (cl *client) HandleMatrixMessage(ctx context.Context, msg *bridgev2.MatrixMessage) (*bridgev2.MatrixMessageResponse, error) {
	id := cl.nextID()
	ch := chatByID(msg.Portal.ID)
	body := msg.Content.Body
	// "fail once": the first try only, to see it sent again
	if strings.Contains(strings.ToLower(body), "fail once") {
		if _, again := failedOnce.LoadOrStore(body, true); !again {
			return nil, fmt.Errorf("the demo network refuses this one once")
		}
	} else if strings.Contains(strings.ToLower(body), "fail") {
		return nil, fmt.Errorf("the demo network refuses messages with “fail” in them")
	}
	// "slow": on its way for a while, to see it taken back
	if strings.Contains(strings.ToLower(body), "slow") {
		select {
		case <-time.After(3 * time.Second):
		case <-ctx.Done():
			return nil, ctx.Err()
		}
	}
	go func() {
		if ch == nil {
			return
		}
		other := ch.dm
		if other == "" && len(ch.members) > 0 {
			other = ch.members[0]
		}
		time.Sleep(1500 * time.Millisecond)
		// read by the other side, then a typing pause, then an answer
		cl.login.QueueRemoteEvent(&simplevent.Receipt{
			EventMeta: simplevent.EventMeta{Type: bridgev2.RemoteEventReadReceipt, PortalKey: cl.portalKey(ch.id),
				Sender: cl.sender(other), Timestamp: time.Now()},
			LastTarget: id,
			Targets:    []networkid.MessageID{id},
		})
		cl.login.QueueRemoteEvent(&simplevent.Typing{
			EventMeta: simplevent.EventMeta{Type: bridgev2.RemoteEventTyping, PortalKey: cl.portalKey(ch.id),
				Sender: cl.sender(other), Timestamp: time.Now()},
			Timeout: 3 * time.Second,
		})
		time.Sleep(2 * time.Second)
		cl.incoming(ch.id, other, "You said: "+body, id)
	}()
	return &bridgev2.MatrixMessageResponse{DB: &database.Message{ID: id, SenderID: cl.me(), Timestamp: time.Now()}}, nil
}

func (cl *client) HandleMatrixEdit(ctx context.Context, msg *bridgev2.MatrixEdit) error { return nil }

func (cl *client) HandleMatrixMessageRemove(ctx context.Context, msg *bridgev2.MatrixMessageRemove) error {
	return nil
}

func (cl *client) PreHandleMatrixReaction(ctx context.Context, msg *bridgev2.MatrixReaction) (bridgev2.MatrixReactionPreResponse, error) {
	return bridgev2.MatrixReactionPreResponse{SenderID: cl.me(), EmojiID: "", Emoji: msg.Content.RelatesTo.Key, MaxReactions: 1}, nil
}

func (cl *client) HandleMatrixReaction(ctx context.Context, msg *bridgev2.MatrixReaction) (*database.Reaction, error) {
	return &database.Reaction{}, nil
}

func (cl *client) HandleMatrixReactionRemove(ctx context.Context, msg *bridgev2.MatrixReactionRemove) error {
	return nil
}

func (cl *client) HandleMatrixReadReceipt(ctx context.Context, msg *bridgev2.MatrixReadReceipt) error {
	return nil
}

func (cl *client) HandleMatrixTyping(ctx context.Context, msg *bridgev2.MatrixTyping) error {
	return nil
}
