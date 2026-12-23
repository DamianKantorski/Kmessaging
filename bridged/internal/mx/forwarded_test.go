package mx

import (
	"encoding/json"
	"testing"

	"maunium.net/go/mautrix/event"
)

// a forwarded photo as the WhatsApp connector sends it since v0.2612
func TestUnwrapForwarded(t *testing.T) {
	photo := &event.Event{Type: event.EventMessage, Content: event.Content{Parsed: &event.MessageEventContent{
		MsgType: event.MsgImage, Body: "look", FileName: "a.jpg", URL: "mxc://x/y",
		Info: &event.FileInfo{MimeType: "image/jpeg", Width: 10, Height: 20}}}}
	wrapped := photo.ToForward().WrapInContent()
	wrapped.RelatesTo = (&event.RelatesTo{}).SetReplyTo("$reply")
	raw, err := json.Marshal(&event.Content{Parsed: wrapped, Raw: map[string]any{"fi.mau.extra": 1}})
	if err != nil {
		t.Fatal(err)
	}
	check := func(raw json.RawMessage) {
		t.Helper()
		var got struct {
			MsgType  string `json:"msgtype"`
			Body     string `json:"body"`
			URL      string `json:"url"`
			Format   string `json:"format"`
			Extra    int    `json:"fi.mau.extra"`
			FWD      bool   `json:"km.forwarded"`
			Original any    `json:"org.matrix.msc4553.forwarded"`
			relation
		}
		if err := json.Unmarshal(raw, &got); err != nil {
			t.Fatal(err)
		}
		if got.MsgType != "m.image" || got.Body != "look" || got.URL != "mxc://x/y" || got.Format != "" ||
			got.Extra != 1 || !got.FWD || got.Original != nil {
			t.Errorf("not unwrapped: %s", raw)
		}
		if got.RelatesTo == nil || got.RelatesTo.InReplyTo == nil || got.RelatesTo.InReplyTo.EventID != "$reply" {
			t.Errorf("the reply is lost: %s", raw)
		}
	}
	check(unwrapForwarded(raw))
	edit, _ := json.Marshal(map[string]any{"msgtype": "m.text", "body": "* look", "m.new_content": json.RawMessage(raw)})
	var e relation
	if err := json.Unmarshal(unwrapForwarded(edit), &e); err != nil {
		t.Fatal(err)
	}
	check(e.NewContent)
	plain := json.RawMessage(`{"msgtype":"m.text","body":"hi"}`)
	if got := unwrapForwarded(plain); string(got) != string(plain) {
		t.Errorf("changed: %s", got)
	}
}
