package api

import (
	"bytes"
	"context"
	"strings"
	"sync"
	"testing"

	"github.com/rs/zerolog"

	"github.com/DamianKantorski/kmessaging/bridged/internal/demo"
)

type lockedBuffer struct {
	sync.Mutex
	bytes.Buffer
}

func (b *lockedBuffer) Write(p []byte) (int, error) {
	b.Lock()
	defer b.Unlock()
	return b.Buffer.Write(p)
}

// what somebody logs in with, and what they write, are not in the log, however
// wrong the request is
func TestSecretsStayOutOfTheLog(t *testing.T) {
	if raceDetector {
		t.Skip("mautrix has a race of its own here")
	}
	log := &lockedBuffer{}
	logger := zerolog.New(log).Level(zerolog.DebugLevel)
	ctx, cancel := context.WithCancel(context.Background())
	srv := &Server{Networks: map[string]*Network{}, Log: logger}
	n := &Network{Name: "demo", Display: "Demo", Conn: &demo.Connector{}}
	srv.Networks["demo"], srv.Order = n, []string{"demo"}
	if err := n.Start(ctx, t.TempDir(), srv, logger); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { cancel(); n.Stop() })
	for _, method := range []string{"login_start", "login_submit", "send", "edit", "search", "people", "nothing like it", "send_media"} {
		for _, params := range []string{
			`{"network":"demo","process":"S3CRET","flow":"S3CRET","input":{"xs":"S3CRET","password":"S3CRET"},"room":"!x","text":"S3CRET","query":"S3CRET","path":"/S3CRET"}`,
			`{"network":"demo","input":"S3CRET","text":["S3CRET"],"query":{"a":"S3CRET"}}`,
			`{"network":"demo","input":{"xs":"S3CRET"`,
		} {
			_, _ = srv.run(ctx, request{Method: method, Params: []byte(params)})
		}
	}
	log.Lock()
	defer log.Unlock()
	for line := range strings.Lines(log.String()) {
		if strings.Contains(line, "S3CRET") {
			t.Errorf("in the log: %s", line)
		}
	}
}
