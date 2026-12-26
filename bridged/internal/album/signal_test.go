//go:build signal

package album

import (
	"testing"

	"go.mau.fi/mautrix-signal/pkg/msgconv"
	"go.mau.fi/mautrix-signal/pkg/signalmeow/protobuf/signalpb"
	"google.golang.org/protobuf/proto"
)

func TestSignalAlbumIsOneMessage(t *testing.T) {
	file := func(mime string) *signalpb.AttachmentPointer {
		return &signalpb.AttachmentPointer{ContentType: proto.String(mime)}
	}
	quote := &signalpb.DataMessage_Quote{}
	var msg *signalpb.DataMessage
	// the first with a long text (its file comes first) and a reply
	msg = joined(msg, &signalpb.DataMessage{Body: proto.String("long"), Quote: quote,
		Attachments: []*signalpb.AttachmentPointer{file(msgconv.LongTextContentType), file("image/jpeg")}})
	msg = joined(msg, &signalpb.DataMessage{Quote: quote, Attachments: []*signalpb.AttachmentPointer{file("video/mp4")}})
	msg = joined(msg, &signalpb.DataMessage{Body: proto.String("other"), Attachments: []*signalpb.AttachmentPointer{file("image/png")}})

	want := []string{"image/jpeg", "video/mp4", "image/png", msgconv.LongTextContentType}
	if len(msg.Attachments) != len(want) {
		t.Fatalf("%d files, want %d", len(msg.Attachments), len(want))
	}
	for i, a := range msg.Attachments {
		if a.GetContentType() != want[i] {
			t.Errorf("file %d is %s, want %s", i, a.GetContentType(), want[i])
		}
	}
	if msg.GetBody() != "long" || msg.Quote != quote {
		t.Errorf("text %q, quote %v", msg.GetBody(), msg.Quote)
	}
}
