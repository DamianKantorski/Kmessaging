package core

import (
	"go.mau.fi/mautrix-meta/pkg/connector"
	"go.mau.fi/mautrix-meta/pkg/igconnector"
	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"maunium.net/go/mautrix/bridgev2"

	"github.com/DamianKantorski/kmessaging/bridged/internal/album"
	"github.com/DamianKantorski/kmessaging/bridged/internal/api"
	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

type addFunc = func(name, display string, conn bridgev2.NetworkConnector, configure func(any)) *api.Network

// set by signal.go, in builds with Signal
var addSignal func(addFunc)

func addNetworks(srv *api.Server, opts Options) {
	add := func(name, display string, conn bridgev2.NetworkConnector, configure func(any)) *api.Network {
		srv.Networks[name] = &api.Network{Name: name, Display: display, Conn: conn, Configure: configure}
		srv.Order = append(srv.Order, name)
		return srv.Networks[name]
	}
	add("whatsapp", "WhatsApp", &waconnector.WhatsAppConnector{}, func(cfg any) {
		c := cfg.(*waconnector.Config)
		// how the phone lists this device (Linked devices), a desktop one
		c.OSName = "Kmessaging"
		c.BrowserName = "desktop"
		// names as the phone shows them, without the bridge's " (WA)"
		c.DisplaynameTemplate = `{{or .FullName .BusinessName .PushName .Phone .RedactedPhone "Unknown user"}}`
		// the app has no room for the status broadcast "chat" (yet)
		c.EnableStatusBroadcast = false
		// archived chats as Matrix clients tag them (pinned: m.favourite)
		c.ArchiveTag = "m.lowpriority"
		// polls as text the app rewrites (their MSC3381 part says what's in them)
		c.ExtEvPolls = false
		// what is older than the phone gave at the login: asked of it
		c.HistorySync.BackwardsOnDemand = true
		if err := c.PostProcess(); err != nil {
			panic(err)
		}
	})
	add("messenger", "Messenger", &connector.MetaConnector{}, func(cfg any) {
		// chats end-to-end encrypted with a PIN-protected history (Messenger's
		// secure storage): the login asks for the PIN, then their history comes
		cfg.(*connector.Config).E2EEBackfill = true
	})
	add("instagram", "Instagram", &igconnector.IGConnector{}, nil)
	if addSignal != nil {
		addSignal(add)
	}
	if opts.Demo {
		add("demo", "Demo", &demo.Connector{}, nil)
	}
	// Instagram's connector sends one picture a message: only grouped here
	srv.Networks["whatsapp"].Together = album.WhatsApp
	srv.Networks["messenger"].Together = album.Messenger
}
