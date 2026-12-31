package api

import (
	"context"
	"errors"
	"sync/atomic"
	"testing"
	"time"

	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"go.mau.fi/util/exsync"
	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/store"
	"go.mau.fi/whatsmeow/types/events"
)

func waitingLogin(connect func() error) *phoneLogin {
	return &phoneLogin{
		WALogin: &waconnector.WALogin{
			Client: whatsmeow.NewClient(&store.Device{}, nil), PhoneCode: true,
			LoginComplete: exsync.NewEvent(), Received515: exsync.NewEvent(), WaitForQRs: exsync.NewEvent(),
			PasskeyRequest: exsync.NewEvent(), PasskeyConfirmation: exsync.NewEvent(), ADVRotate: exsync.NewEvent(),
		},
		connect: connect, until: time.Now().Add(time.Minute),
	}
}

func comes(e *exsync.Event) bool {
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	return e.Wait(ctx) == nil
}

// the code is waited for over a break, and over a try that fails; then the
// phone's answer ends it as if nothing had happened
func TestPhoneLoginOutlivesBreak(t *testing.T) {
	var tries atomic.Int32
	again := make(chan struct{})
	p := waitingLogin(func() error {
		if tries.Add(1) == 1 {
			return errors.New("no network")
		}
		close(again)
		return nil
	})
	p.handle(&events.Disconnected{})
	select {
	case <-again:
	case <-time.After(10 * time.Second):
		t.Fatal("not connected again")
	}
	p.handle(&events.QR{Codes: []string{"new"}})
	if p.LoginComplete.IsSet() {
		t.Fatal("ended by the break:", p.LoginError)
	}
	p.handle(&events.PairSuccess{})
	// closed by WhatsApp right after, with or without saying so
	p.handle(&events.Disconnected{})
	if !comes(p.LoginComplete) || !comes(p.Received515) || p.LoginError != nil || p.LoginSuccess == nil {
		t.Fatal("not logged in:", p.LoginError)
	}
	if n := tries.Load(); n != 2 {
		t.Fatal("connected", n, "times")
	}
}

func TestPhoneLoginEnds(t *testing.T) {
	p := waitingLogin(func() error { return errors.New("no network") })
	p.until = time.Now().Add(-time.Second)
	p.handle(&events.Disconnected{})
	if !comes(p.LoginComplete) || !errors.Is(p.LoginError, waconnector.ErrLoginTimeout) {
		t.Fatal("an old code is still waited for:", p.LoginError)
	}

	// cancelled: no more tries
	var tries atomic.Int32
	p = waitingLogin(func() error { tries.Add(1); return errors.New("no network") })
	p.Closed.Store(true)
	p.handle(&events.Disconnected{})
	p.reconnect()
	if tries.Load() != 0 {
		t.Fatal("connects after the login was cancelled")
	}
}

func TestLastingLogin(t *testing.T) {
	if _, ok := lastingLogin(&waconnector.WALogin{PhoneCode: true}).(*phoneLogin); !ok {
		t.Error("a login with a code is the connector's own")
	}
	if _, ok := lastingLogin(&waconnector.WALogin{}).(*waconnector.WALogin); !ok {
		t.Error("a login with a QR code is not the connector's own")
	}
}
