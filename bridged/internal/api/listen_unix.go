//go:build !windows

package api

import (
	"net"
	"os"
)

// listen: a Unix socket only its user can open
func listen(path string) (net.Listener, error) {
	_ = os.Remove(path)
	l, err := net.Listen("unix", path)
	if err != nil {
		return nil, err
	}
	_ = os.Chmod(path, 0o600)
	return l, nil
}
