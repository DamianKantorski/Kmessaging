//go:build signal

package main

import (
	"go.mau.fi/mautrix-signal/pkg/connector"

	"github.com/DamianKantorski/kmessaging/bridged/internal/album"
)

// Signal needs its own library, libsignal (packaging/libsignal.sh), to link:
// so only with the build tag, which the packages set; the rest builds and is
// tested without it.
func init() {
	addSignal = func(add addFunc) {
		n := add("signal", "Signal", &connector.SignalConnector{}, func(cfg any) {
			c := cfg.(*connector.SignalConfig)
			// how the phone lists this device (Linked devices)
			c.DeviceName = "Kmessaging"
			// one user's own app: names and pictures as their phone has them
			c.DisplaynameTemplate = `{{or .Nickname .ContactName .ProfileName .PhoneNumber .Username "Unknown user"}}`
			c.UseContactAvatars = true
			c.UseOutdatedProfiles = true
			c.NumberInTopic = false
			// (a picture on the bridge author's server)
			c.NoteToSelfAvatar = ""
			// polls as text the app rewrites, as WhatsApp's
			c.ExtEvPolls = false
			if err := c.PostProcess(); err != nil {
				panic(err)
			}
		})
		n.Together = album.Signal
	}
}
