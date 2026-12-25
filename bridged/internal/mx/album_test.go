package mx

import (
	"encoding/json"
	"testing"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/bridgev2/networkid"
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

// the parts of one message in a batch: the first has no part ID
func TestAlbumsOfABatch(t *testing.T) {
	x := func(id, part string) *bridgev2.MatrixSendExtra {
		return &bridgev2.MatrixSendExtra{MessageMeta: &database.Message{ID: networkid.MessageID(id), PartID: networkid.PartID(part)}}
	}
	got := albumsOf([]*bridgev2.MatrixSendExtra{x("one", ""), x("three", ""), x("three", "1"), x("three", "10"), nil})
	want := []albumPart{{}, {"three", 0}, {"three", 1}, {"three", 10}, {}}
	for i := range want {
		if got[i] != want[i] {
			t.Errorf("%d: %v, want %v", i, got[i], want[i])
		}
	}
}
