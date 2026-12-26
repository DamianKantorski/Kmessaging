package mx

import (
	"encoding/json"
	"testing"

	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

func TestUnsupportedKind(t *testing.T) {
	cases := map[string]string{
		`{"msgtype":"m.notice","body":"Unsupported message\n\nPlease open in the Messenger app","fi.mau.meta.temporary_unsupported_type":"Armadillo ExtendedContentMessage"}`: "xma",
		`{"msgtype":"m.notice","body":"Unsupported message","fi.mau.unsupported":true}`:                                                                                       "other",
		`{"msgtype":"m.notice","body":"Unsupported message. Use the Instagram app to view."}`:                                                                                 "other",
		`{"msgtype":"m.notice","body":"Payments are not yet supported"}`:                                                                                                      "other",
		`{"msgtype":"m.notice","body":"Attachment no longer available photo.jpg"}`:                                                                                            "other",
		`{"msgtype":"m.text","body":"Unsupported message"}`:                                                                                                                   "",
		`{"msgtype":"m.notice","body":"hello"}`:                                                                                                                               "",
	}
	for in, want := range cases {
		if got := unsupportedKind(json.RawMessage(in)); got != want {
			t.Errorf("%s: got %q, want %q", in, got, want)
		}
		if want != "" {
			if p := previewOf(&store.Event{Type: "m.room.message", Content: json.RawMessage(in)}); p != "unsupported:"+want {
				t.Errorf("preview %s: got %q", in, p)
			}
		}
	}
}
