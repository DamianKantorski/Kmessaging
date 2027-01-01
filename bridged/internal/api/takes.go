package api

import (
	"context"
	"encoding/json"

	"maunium.net/go/mautrix/event"
	"maunium.net/go/mautrix/id"
)

// takes: what kinds of files a chat's network takes ("image", "video",
// "audio", "file"), each with its types ("image/png", "audio/*", "*/*"); one that isn't there is refused. The network's connector
// checks a message against the same before it sends it. sizes: how many bytes
// a file of a kind may have, where the network says.
func (s *Server) takes(ctx context.Context, raw json.RawMessage) (any, error) {
	p, err := decode[struct {
		Network string `json:"network"`
		Room    string `json:"room"`
	}](raw)
	if err != nil {
		return nil, err
	}
	n, err := s.network(p.Network)
	if err != nil {
		return nil, err
	}
	portal, err := n.Bridge.GetPortalByMXID(ctx, id.RoomID(p.Room))
	if err != nil {
		return nil, err
	} else if portal == nil {
		return nil, errf("no_room", "no such chat")
	}
	user, err := n.Bridge.GetUserByMXID(ctx, n.MX.MeMXID())
	if err != nil {
		return nil, err
	}
	login, _, err := portal.FindPreferredLogin(ctx, user, false)
	if err != nil {
		return nil, err
	} else if login == nil || login.Client == nil {
		return nil, errf("logged_out", "not logged in")
	}
	kinds, sizes := map[string][]string{}, map[string]int64{}
	caps := login.Client.GetCapabilities(ctx, portal)
	for name, msgType := range map[string]event.MessageType{
		"image": event.MsgImage, "video": event.MsgVideo, "audio": event.MsgAudio, "file": event.MsgFile} {
		f := caps.File[msgType]
		if f == nil {
			continue
		}
		mimes := []string{}
		for mime, level := range f.MimeTypes {
			if !level.Reject() {
				mimes = append(mimes, mime)
			}
		}
		kinds[name] = mimes
		if f.MaxSize > 0 {
			sizes[name] = f.MaxSize
		}
	}
	return map[string]any{"kinds": kinds, "sizes": sizes}, nil
}
