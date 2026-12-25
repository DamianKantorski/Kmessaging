package album

import (
	"testing"

	"go.mau.fi/mautrix-meta/pkg/messagix/table"
	"go.mau.fi/whatsmeow/proto/waCommon"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"google.golang.org/protobuf/proto"
	"maunium.net/go/mautrix/event"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

func TestWhatsAppAlbum(t *testing.T) {
	item := func(k event.MessageType) *mx.AlbumItem {
		return &mx.AlbumItem{Content: &event.MessageEventContent{MsgType: k}}
	}
	h := albumHead([]*mx.AlbumItem{item(event.MsgImage), item(event.MsgVideo), item(event.MsgImage)})
	if a := h.GetAlbumMessage(); a.GetExpectedImageCount() != 2 || a.GetExpectedVideoCount() != 1 {
		t.Errorf("head: %v", a)
	}
	msg := &waE2E.Message{ImageMessage: &waE2E.ImageMessage{}}
	inAlbum(msg, &waCommon.MessageKey{ID: proto.String("HEAD")})
	a := msg.GetMessageContextInfo().GetMessageAssociation()
	if a.GetAssociationType() != waE2E.MessageAssociation_MEDIA_ALBUM || a.GetParentMessageKey().GetID() != "HEAD" {
		t.Errorf("association: %v", a)
	}
	if len(msg.GetMessageContextInfo().GetMessageSecret()) != 32 || msg.ImageMessage == nil {
		t.Errorf("message: %v", msg)
	}
}

func TestMessengerChats(t *testing.T) {
	if oneMessage(table.ENCRYPTED_OVER_WA_ONE_TO_ONE) || oneMessage(table.ENCRYPTED_OVER_WA_GROUP) {
		t.Error("an encrypted chat takes one file a message")
	}
	if !oneMessage(table.ONE_TO_ONE) || !oneMessage(table.GROUP_THREAD) {
		t.Error("an ordinary chat takes several")
	}
}
