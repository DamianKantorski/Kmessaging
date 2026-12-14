package mx

import (
	"encoding/json"
	"testing"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
)

func TestAlbumOf(t *testing.T) {
	part := &bridgev2.MatrixSendExtra{MessageMeta: &database.Message{ID: "mid.1", PartID: "attachment_1"}}
	whole := &bridgev2.MatrixSendExtra{MessageMeta: &database.Message{ID: "3EB0ABC"}}
	if got := albumOf(part); got != (albumPart{"mid.1", 1}) {
		t.Errorf("a part: got %v", got)
	}
	if got := albumOf(whole); got != (albumPart{}) {
		t.Errorf("a whole message: got %v", got)
	}
	if got := albumOf(nil); got != (albumPart{}) {
		t.Errorf("no extra: got %v", got)
	}
}

func TestWithAlbum(t *testing.T) {
	in := json.RawMessage(`{"msgtype":"m.image","body":"a.jpg"}`)
	var out map[string]any
	if err := json.Unmarshal(withAlbum(in, albumPart{"mid.1", 2}), &out); err != nil {
		t.Fatal(err)
	}
	if out["km.album"] != "mid.1" || out["km.album_part"] != float64(2) || out["msgtype"] != "m.image" || out["body"] != "a.jpg" {
		t.Errorf("got %v", out)
	}
	if string(withAlbum(in, albumPart{})) != string(in) {
		t.Error("no album changed the content")
	}
}
