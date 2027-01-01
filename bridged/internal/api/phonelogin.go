package api

import (
	"context"
	"errors"
	"net/http"
	"strings"
	"sync/atomic"
	"time"

	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waCompanionReg"
	"go.mau.fi/whatsmeow/store"
	"go.mau.fi/whatsmeow/types/events"
	"google.golang.org/protobuf/proto"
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
	// no more tries and codes after
	until time.Time
	// WhatsApp takes a code for a few minutes, and a new one is shown then:
	// with the app on that very phone, finding the place to type it takes a while
	lasts     time.Duration
	codeUntil atomic.Int64
	// connected, and told so by WhatsApp: a code can be asked for
	ready        atomic.Bool
	reconnecting atomic.Bool
	// another code for the same number, and the step it is shown in: the
	// phone may ask for one, and the first is then refused
	another func(ctx context.Context) (string, error)
	shown   *bridgev2.LoginStep
	codes   chan string
	asking  atomic.Bool
}

const (
	phoneCodeFor   = 150 * time.Second
	phoneLoginFor  = 12 * time.Minute
	reconnectPause = 2 * time.Second
	anotherCodeIn  = 30 * time.Second
)

var (
	_ bridgev2.LoginProcessUserInput      = (*phoneLogin)(nil)
	_ bridgev2.LoginProcessDisplayAndWait = (*phoneLogin)(nil)
	_ bridgev2.LoginProcessWithParams     = (*phoneLogin)(nil)
)

// lastingLogin: the login as the connector made it, or one that lasts
func lastingLogin(proc bridgev2.LoginProcess) bridgev2.LoginProcess {
	wl, ok := proc.(*waconnector.WALogin)
	if !ok {
		return proc
	}
	introduce(wl)
	if wl.PhoneCode {
		return &phoneLogin{WALogin: wl, codes: make(chan string, 1)}
	}
	return proc
}

// introduce says what the device that connects now is. A code is asked for as
// "Chrome (Linux)", the names WhatsApp allows for it, and only works when the
// device says the same of itself (the connector's notes on 0.10.0); with a QR
// code it goes by the app's name.
func introduce(wl *waconnector.WALogin) {
	name, kind := "Linux", "CHROME"
	if !wl.PhoneCode {
		if wl.Main == nil || wl.Main.Config.OSName == "" {
			return
		}
		name, kind = wl.Main.Config.OSName, strings.ToUpper(wl.Main.Config.BrowserName)
	}
	store.DeviceProps.Os = proto.String(name)
	if id, ok := waCompanionReg.DeviceProps_PlatformType_value[kind]; ok {
		store.DeviceProps.PlatformType = waCompanionReg.DeviceProps_PlatformType(id).Enum()
	}
}

func (p *phoneLogin) SubmitUserInput(ctx context.Context, input map[string]string) (*bridgev2.LoginStep, error) {
	step, err := p.WALogin.SubmitUserInput(ctx, input)
	if err != nil || step == nil || step.Type != bridgev2.LoginStepTypeDisplayAndWait {
		return step, err
	}
	p.Log.Info().Msg("Code shown, waiting for it to be typed on the phone")
	p.shown = step
	p.another = func(ctx context.Context) (string, error) {
		return p.Client.PairPhone(ctx, input["phone_number"], false, whatsmeow.PairClientChrome, "Chrome (Linux)")
	}
	p.connect = p.Client.Connect
	p.until = time.Now().Add(phoneLoginFor)
	p.lasts = phoneCodeFor
	p.ready.Store(true)
	p.coded()
	// from here on what happens is heard here, not by the connector
	p.Client.RemoveEventHandler(p.EventHandlerID)
	if p.LoginComplete.IsSet() && errors.Is(p.LoginError, waconnector.ErrLoginDisconnected) {
		p.LoginError = nil
		p.LoginComplete.Clear()
	}
	p.EventHandlerID = p.Client.AddEventHandler(p.handle)
	go p.keepFresh()
	if !p.Client.IsConnected() {
		go p.reconnect()
	}
	return step, nil
}

// Wait is the connector's, but for a new code to show
func (p *phoneLogin) Wait(ctx context.Context) (*bridgev2.LoginStep, error) {
	if !p.PasskeyConfirmPending {
		select {
		case <-ctx.Done():
		case <-p.PasskeyRequest.GetChan():
		case <-p.LoginComplete.GetChan():
		case code := <-p.codes:
			step, params := *p.shown, *p.shown.DisplayAndWaitParams
			params.Data = code
			step.DisplayAndWaitParams = &params
			return &step, nil
		}
	}
	return p.WALogin.Wait(ctx)
}

func (p *phoneLogin) coded() { p.codeUntil.Store(time.Now().Add(p.lasts).UnixNano()) }

// keepFresh shows a new code each time the last one gets old
func (p *phoneLogin) keepFresh() {
	for !p.Closed.Load() && !p.LoginComplete.IsSet() && !p.PasskeyRequest.IsSet() {
		if time.Now().After(p.until) {
			p.fail(waconnector.ErrLoginTimeout)
			return
		}
		if p.ready.Load() && time.Now().UnixNano() > p.codeUntil.Load() {
			p.Log.Info().Msg("The code is old, asking for another")
			p.refresh()
		}
		time.Sleep(min(p.lasts/4, time.Second))
	}
}

// refresh gets another code in place of the one shown
func (p *phoneLogin) refresh() {
	if !p.asking.CompareAndSwap(false, true) {
		return
	}
	defer p.asking.Store(false)
	ctx, cancel := context.WithTimeout(context.Background(), anotherCodeIn)
	defer cancel()
	code, err := p.another(ctx)
	if p.Closed.Load() {
		return
	}
	if err != nil {
		p.Log.Err(err).Msg("No new code")
		p.fail(waconnector.ErrLoginTimeout)
		return
	}
	p.coded()
	p.Log.Info().Msg("Another code shown")
	// (one not shown yet is old)
	select {
	case <-p.codes:
	default:
	}
	p.codes <- code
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
	case *events.QR:
		// (a new connection brings new QR codes; nobody looks at them)
		p.ready.Store(true)
	case *events.RotateADVSecret, *events.KeepAliveRestored:
	case *events.Disconnected:
		p.ready.Store(false)
		if p.LoginSuccess != nil {
			// paired: it was to be closed now, and opened as the account's
			p.Received515.Set()
			return
		}
		p.Log.Info().Msg("Connection lost while waiting for the code, connecting again")
		go p.reconnect()
	case *events.KeepAliveTimeout:
		if p.LoginSuccess == nil {
			p.ready.Store(false)
			p.Log.Info().Msg("No answer while waiting for the code, connecting again")
			go func() {
				p.Client.Disconnect()
				p.reconnect()
			}()
		}
	case *events.ManualLoginReconnect:
		p.Received515.Set()
	case *events.PairCodeRefresh:
		p.Log.Info().Bool("by_hand", evt.ForceManualRefresh).Msg("The phone wants another code")
		// (not here: the answer comes by way of whoever calls this)
		go p.refresh()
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
