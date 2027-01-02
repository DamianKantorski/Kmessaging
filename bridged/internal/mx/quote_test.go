package mx

import (
	"context"
	"encoding/json"
	"path/filepath"
	"testing"

	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

// what a quote shows of each kind of message, and nothing of a deleted one
func TestQuotePicture(t *testing.T) {
	ctx := context.Background()
	s, err := store.Open(filepath.Join(t.TempDir(), "q.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	c := &Connector{Store: s}
	for _, n := range []string{"pic", "small", "film", "card"} {
		if err = s.PutMedia(ctx, &store.Media{URI: "mxc://x/" + n, Path: "/m/" + n}); err != nil {
			t.Fatal(err)
		}
	}
	card := `"com.beeper.linkpreviews":[{"matched_url":"https://a.b/c","og:title":"T","og:image":"mxc://x/card"}]`
	for _, x := range []struct {
		name, kind, content, edited string
		redacted                    bool
		want                        ReplyRow
	}{
		{"photo", "m.room.message", `{"msgtype":"m.image","url":"mxc://x/pic","info":{"mimetype":"image/jpeg","thumbnail_url":"mxc://x/small"}}`, "", false, ReplyRow{ThumbPath: "/m/pic"}},
		{"photo not here", "m.room.message", `{"msgtype":"m.image","url":"mxc://x/gone"}`, "", false, ReplyRow{}},
		{"film", "m.room.message", `{"msgtype":"m.video","url":"mxc://x/film"}`, "", false, ReplyRow{Video: true, VideoPath: "/m/film"}},
		{"film with a picture", "m.room.message", `{"msgtype":"m.video","url":"mxc://x/film","info":{"thumbnail_url":"mxc://x/small"}}`, "", false, ReplyRow{Video: true, ThumbPath: "/m/small"}},
		{"lottie sticker", "m.sticker", `{"url":"mxc://x/pic","info":{"mimetype":"video/lottie+json"}}`, "", false, ReplyRow{}},
		{"voice", "m.room.message", `{"msgtype":"m.audio","url":"mxc://x/film"}`, "", false, ReplyRow{}},
		{"words", "m.room.message", `{"msgtype":"m.text","body":"hi"}`, "", false, ReplyRow{}},
		{"link", "m.room.message", `{"msgtype":"m.text","body":"a\nhttps://a.b/c"}`, "", false, ReplyRow{Text: "a\nhttps://a.b/c"}},
		{"link with a card", "m.room.message", `{"msgtype":"m.text","body":"https://a.b/c",` + card + `}`, "", false, ReplyRow{Text: "https://a.b/c", ThumbPath: "/m/card", LinkTitle: "T"}},
		{"link edited away", "m.room.message", `{"msgtype":"m.text","body":"https://a.b/c",` + card + `}`, `{"msgtype":"m.text","body":"no"}`, false, ReplyRow{}},
		{"deleted", "m.room.message", `{"msgtype":"m.image","url":"mxc://x/pic"}`, "", true, ReplyRow{}},
		{"junk", "m.room.message", `{"msgtype":5,"info":[]}`, "", false, ReplyRow{}},
	} {
		var got ReplyRow
		e := &store.Event{Type: x.kind, Content: json.RawMessage(x.content), Redacted: x.redacted}
		if x.edited != "" {
			e.Edited = json.RawMessage(x.edited)
		}
		got.picture(ctx, c, e)
		if got != x.want {
			t.Errorf("%s: %+v", x.name, got)
		}
	}
}
