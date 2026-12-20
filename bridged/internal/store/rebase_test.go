package store

import (
	"context"
	"os"
	"path/filepath"
	"testing"
)

func TestRebaseMedia(t *testing.T) {
	dir := t.TempDir()
	s, err := Open(filepath.Join(dir, "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	ctx := context.Background()
	media := filepath.Join(dir, "media")
	os.MkdirAll(media, 0o700)
	os.WriteFile(filepath.Join(media, "abc.jpg"), []byte("x"), 0o600)
	s.PutMedia(ctx, &Media{URI: "mxc://a", Path: `C:\Users\u\AppData\Local\kmessaging-dev-bridged\whatsapp\media\abc.jpg`})
	s.PutMedia(ctx, &Media{URI: "mxc://b", Path: "/old/place/gone.jpg"})
	s.PutMedia(ctx, &Media{URI: "mxc://c", Path: filepath.Join(media, "abc.jpg")})
	n, err := s.RebaseMedia(ctx, media)
	if err != nil || n != 1 {
		t.Fatalf("moved %d, %v", n, err)
	}
	if m, _ := s.Media(ctx, "mxc://a"); m.Path != filepath.Join(media, "abc.jpg") {
		t.Fatalf("a: %s", m.Path)
	}
	if m, _ := s.Media(ctx, "mxc://b"); m.Path != "/old/place/gone.jpg" {
		t.Fatalf("b: %s", m.Path)
	}
}
