package mx

import (
	"context"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"

	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
)

// what a file from the network is called decides nothing but its ending: it
// stays in the media folder, under a name of ours
func TestFileNamesFromTheNetwork(t *testing.T) {
	ctx := context.Background()
	dir := t.TempDir()
	s, err := store.Open(filepath.Join(dir, "store.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	c := &Connector{Store: s, MediaDir: filepath.Join(dir, "media"), Server: "x"}
	ours := regexp.MustCompile(`^[0-9a-f]{40}(\.[a-z0-9]{1,5})?$`)
	for i, name := range []string{"a.jpg", "../../x.sh", "/etc/passwd", `..\..\x.exe`, "a.b/../c", "..", ".", "", "x.", "a.JPG", "a.j:x", "a.j\n", "a.\x00b",
		"a. b", "x.tar.gz", "a.żół", strings.Repeat("long", 2000) + ".png", "a./..", "con", "a.%2f", "a.j\\x"} {
		uri, err := c.saveMedia(ctx, strings.NewReader(name+string(rune('a'+i))), name, "image/png")
		if err != nil {
			t.Errorf("%q: %v", name, err)
			continue
		}
		path, err := c.MediaPath(ctx, string(uri))
		if err != nil {
			t.Fatal(err)
		}
		if filepath.Dir(path) != c.MediaDir || !ours.MatchString(filepath.Base(path)) {
			t.Errorf("%q became %q", name, path)
		}
	}
	files, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	for _, f := range files {
		if f.Name() != "media" && !strings.HasPrefix(f.Name(), "store.db") {
			t.Errorf("outside the media folder: %s", f.Name())
		}
	}
}
