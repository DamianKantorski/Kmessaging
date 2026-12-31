package core

import (
	"os"
	"path/filepath"
)

// ownTemp gives this process a folder of its own for temporary files: what is
// fetched is written to one first, here and in the networks' libraries
// (os.CreateTemp). Go's own choice on Android, /data/local/tmp, is not an
// app's to write to. With the data folder taken, what is in it is left over
// from a bridge that was killed.
func ownTemp(dataDir string) error {
	dir := filepath.Join(dataDir, "tmp")
	if err := os.RemoveAll(dir); err != nil {
		return err
	}
	if err := os.Mkdir(dir, 0o700); err != nil {
		return err
	}
	return os.Setenv("TMPDIR", dir)
}
