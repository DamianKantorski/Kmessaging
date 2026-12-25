// Package album sends several photos and videos as the network's own album,
// which mautrix's connectors only receive. They go through the connectors'
// own clients and converters, and are noted in the bridge's database as if
// the connector had sent them, so that receipts, reactions and deleting work.
package album

import (
	"context"
	"crypto/rand"
	"fmt"

	waconnector "go.mau.fi/mautrix-whatsapp/pkg/connector"
	"go.mau.fi/mautrix-whatsapp/pkg/waid"
	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waCommon"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/event"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

func secret() []byte {
	b := make([]byte, 32)
	_, _ = rand.Read(b)
	return b
}

// albumHead: the message that says an album follows, and how many of what
func albumHead(items []*mx.AlbumItem) *waE2E.Message {
	var images, videos uint32
	for _, it := range items {
		if it.Content.MsgType == event.MsgVideo {
			videos++
		} else {
			images++
		}
	}
	return &waE2E.Message{
		AlbumMessage:       &waE2E.AlbumMessage{ExpectedImageCount: &images, ExpectedVideoCount: &videos},
		MessageContextInfo: &waE2E.MessageContextInfo{MessageSecret: secret()},
	}
}

// inAlbum: a photo or video marked as one of the album's
func inAlbum(msg *waE2E.Message, head *waCommon.MessageKey) {
	if msg.MessageContextInfo == nil {
		msg.MessageContextInfo = &waE2E.MessageContextInfo{}
	}
	if len(msg.MessageContextInfo.MessageSecret) == 0 {
		msg.MessageContextInfo.MessageSecret = secret()
	}
	msg.MessageContextInfo.MessageAssociation = &waE2E.MessageAssociation{
		AssociationType:  waE2E.MessageAssociation_MEDIA_ALBUM.Enum(),
		ParentMessageKey: head,
	}
}

// WhatsApp: an album is a message of its own, and the photos ordinary
// messages that point at it. A client that knows no albums shows the photos.
func WhatsApp(ctx context.Context, login *bridgev2.UserLogin, portal *bridgev2.Portal, items []*mx.AlbumItem, replyTo *database.Message) bool {
	wa, ok := login.Client.(*waconnector.WhatsAppClient)
	if !ok || wa.Client == nil || len(items) < 2 {
		return false
	}
	for _, it := range items {
		if it.Content.MsgType != event.MsgImage && it.Content.MsgType != event.MsgVideo {
			return false
		}
	}
	chat, err := waid.ParsePortalID(portal.ID)
	if err != nil || chat == types.StatusBroadcastJID {
		return false
	}
	if meta, ok := portal.Metadata.(*waid.PortalMetadata); !ok || meta.CommunityAnnouncementGroup {
		return false
	}
	resp, err := wa.Client.SendMessage(ctx, chat, albumHead(items))
	if err != nil {
		// (not connected, no right to write here: each says so itself)
		return false
	}
	head := &waCommon.MessageKey{
		RemoteJID: proto.String(chat.String()),
		FromMe:    proto.Bool(true),
		ID:        proto.String(resp.ID),
	}
	for _, it := range items {
		if !it.Begin() {
			continue
		}
		sent, err := sendWhatsApp(ctx, wa, chat, portal, it, head, replyTo)
		if err != nil {
			it.Failed(err)
		} else {
			it.Sent(sent)
		}
		replyTo = nil // the first one's
	}
	return true
}

func sendWhatsApp(ctx context.Context, wa *waconnector.WhatsAppClient, chat types.JID, portal *bridgev2.Portal, it *mx.AlbumItem,
	head *waCommon.MessageKey, replyTo *database.Message) (*database.Message, error) {
	msg, req, err := wa.Main.MsgConv.ToWhatsApp(ctx, wa.Client, it.Event, it.Content, replyTo, nil, portal, nil)
	if err != nil {
		return nil, fmt.Errorf("failed to convert message: %w", err)
	}
	if req == nil {
		req = &whatsmeow.SendRequestExtra{}
	}
	inAlbum(msg, head)
	resp, err := wa.Client.SendMessage(ctx, chat, msg, *req)
	if err != nil {
		return nil, err
	}
	return &database.Message{
		ID:        waid.MakeMessageID(chat, resp.Sender, resp.ID),
		SenderID:  waid.MakeUserID(resp.Sender),
		Timestamp: resp.Timestamp,
		Metadata:  &waid.MessageMetadata{SenderDeviceID: wa.JID.Device},
	}, nil
}
