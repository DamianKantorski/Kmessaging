package mx

import (
	"encoding/json"
	"testing"
)

// what a network's connector makes of a message, in any form: read without a
// panic, and what is stored of it is still JSON
func FuzzContent(f *testing.F) {
	for _, s := range []string{
		`{"msgtype":"m.text","body":"hi"}`,
		`{"msgtype":"m.text","body":"hi","m.relates_to":{"rel_type":"m.replace","event_id":"$1"},"m.new_content":{"body":"x"}}`,
		`{"msgtype":"m.image","body":"a.jpg","info":{"w":1,"h":-1,"size":1e30}}`,
		`{"body":null}`, `{"body":{"a":[]}}`, `[]`, `null`, `"x"`, `{"m.relates_to":7}`, `{"km.album":5,"km.album_part":"x"}`,
		`{"msgtype":"m.notice","body":"Unsupported message","fi.mau.meta.temporary_unsupported_type":"x"}`,
		`{"msgtype":"m.text","format":"org.matrix.custom.html","formatted_body":"<p data-forwarded-from><em>↷ Forwarded</em></p>","body":"↷ Forwarded\n\n> x"}`,
		`{"com.beeper.linkpreviews":[{"matched_url":5}]}`,
	} {
		f.Add([]byte(s))
	}
	f.Fuzz(func(t *testing.T, raw []byte) {
		if !json.Valid(raw) {
			return
		}
		out := withAlbum(unwrapForwarded(raw), albumPart{ID: "a", Index: 3})
		if !json.Valid(out) {
			t.Errorf("%s became %s", raw, out)
		}
		_ = unsupportedKind(out)
		var rel relation
		_ = json.Unmarshal(out, &rel)
	})
}
