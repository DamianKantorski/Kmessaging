package api

import (
	"context"
	"errors"
	"net/http"
	"sync/atomic"
	"time"

	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types/events"
	"maunium.net/go/mautrix/bridgev2"
)

// phoneLogin is WhatsApp's login with a code typed on the phone, which goes on
// when the connection breaks while it waits. The connector's own ends at the
// first break; and with the app on that very phone, one has to leave it for
// WhatsApp to type the code, and the system may cut off what is not on the
// screen. The code, and the keys it stands for, are the client's: they are
// good on its next connection too.
type phoneLogin struct {
	*waconnector.WALogin
	connect func() error
	// no more tries after: WhatsApp takes a code for a few minutes
	until        time.Time
	reconnecting atomic.Bool
}

const (
	phoneCodeFor   = 3 * time.Minute
	reconnectPause = 2 * time.Second
)

var (
	_ bridgev2.LoginProcessUserInput      = (*phoneLogin)(nil)
	_ bridgev2.LoginProcessDisplayAndWait = (*phoneLogin)(nil)
	_ bridgev2.LoginProcessWithParams     = (*phoneLogin)(nil)
)

// lastingLogin: the login as the connector made it, or one that lasts
func lastingLogin(proc bridgev2.LoginProcess) bridgev2.LoginProcess {
	if wl, ok := proc.(*waconnector.WALogin); ok && wl.PhoneCode {
		return &phoneLogin{WALogin: wl}
	}
	return proc
}

func (p *phoneLogin) SubmitUserInput(ctx context.Context, input map[string]string) (*bridgev2.LoginStep, error) {
	step, err := p.WALogin.SubmitUserInput(ctx, input)
	if err != nil || step == nil || step.Type != bridgev2.LoginStepTypeDisplayAndWait {
		return step, err
	}
	p.connect = p.Client.Connect
	p.until = time.Now().Add(phoneCodeFor)
	// from here on what happens is heard here, not by the connector
	p.Client.RemoveEventHandler(p.EventHandlerID)
	if p.LoginComplete.IsSet() && errors.Is(p.LoginError, waconnector.ErrLoginDisconnected) {
		p.LoginError = nil
		p.LoginComplete.Clear()
	}
	p.EventHandlerID = p.Client.AddEventHandler(p.handle)
	if !p.Client.IsConnected() {
		go p.reconnect()
	}
	return step, nil
}

func (p *phoneLogin) fail(err error) {
	p.LoginError = err
	p.LoginComplete.Set()
}

// handle is the connector's handleEvent, but for the breaks
func (p *phoneLogin) handle(raw any) {
	if p.Closed.Load() {
		return
	}
	switch evt := raw.(type) {
	case *events.QR, *events.RotateADVSecret, *events.KeepAliveRestored:
		// (a new connection brings new QR codes; nobody looks at them)
	case *events.Disconnected:
		if p.LoginSuccess != nil {
			// paired: it was to be closed now, and opened as the account's
			p.Received515.Set()
			return
		}
		p.Log.Info().Msg("Connection lost while waiting for the code, connecting again")
		go p.reconnect()
	case *events.KeepAliveTimeout:
		if p.LoginSuccess == nil {
			p.Log.Info().Msg("No answer while waiting for the code, connecting again")
			go func() {
				p.Client.Disconnect()
				p.reconnect()
			}()
		}
	case *events.ManualLoginReconnect:
		p.Received515.Set()
	case *events.PairSuccess:
		p.Log.Info().Msg("Paired")
		p.LoginSuccess = evt
		p.LoginComplete.Set()
	case *events.PairError:
		p.Log.Err(evt.Error).Msg("Pairing failed")
		p.fail(bridgev2.RespError{ErrCode: "FI.MAU.WHATSAPP.PAIR_ERROR", Err: evt.Error.Error(), StatusCode: http.StatusInternalServerError})
	case *events.PairPasskeyRequest:
		p.PasskeyRequestData = evt
		p.PasskeyRequest.Set()
	case *events.PairPasskeyConfirmation:
		p.PasskeyConfirmationData = evt
		p.PasskeyConfirmation.Set()
	case *events.PairPasskeyError:
		p.fail(evt.Error)
	case *events.ClientOutdated:
		p.fail(waconnector.ErrLoginClientOutdated)
	case *events.QRScannedWithoutMultidevice:
		p.fail(waconnector.ErrLoginMultideviceNotEnabled)
	case *events.Connected, *events.ConnectFailure, *events.LoggedOut, *events.TemporaryBan:
		p.Log.Warn().Type("event_type", evt).Msg("Unexpected while waiting for the code")
		p.fail(waconnector.ErrUnexpectedDisconnect)
	default:
		p.Log.Info().Type("event_type", evt).Msg("While waiting for the code")
	}
}

// reconnect tries until it is connected, the login ended or the code is old
func (p *phoneLogin) reconnect() {
	if !p.reconnecting.CompareAndSwap(false, true) {
		return
	}
	defer p.reconnecting.Store(false)
	for !p.Closed.Load() {
		if time.Now().After(p.until) {
			p.fail(waconnector.ErrLoginTimeout)
			return
		}
		err := p.connect()
		if err == nil || errors.Is(err, whatsmeow.ErrAlreadyConnected) {
			if p.Closed.Load() {
				// (cancelled meanwhile)
				p.Client.Disconnect()
			}
			p.Log.Info().Msg("Connected again, waiting for the code")
			return
		}
		p.Log.Info().Err(err).Msg("Not connected yet")
		time.Sleep(reconnectPause)
	}
}
