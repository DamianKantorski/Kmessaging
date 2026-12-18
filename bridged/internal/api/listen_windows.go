//go:build windows

package api

import (
	"net"

	"github.com/Microsoft/go-winio"
)

// listen: a named pipe (\\.\pipe\<name>, what Qt's QLocalSocket opens on
// Windows) only its owner, the user running the daemon, may open
func listen(path string) (net.Listener, error) {
	return winio.ListenPipe(path, &winio.PipeConfig{
		SecurityDescriptor: "D:P(A;;GA;;;OW)",
		MessageMode:        false,
		InputBufferSize:    1 << 16,
		OutputBufferSize:   1 << 16,
	})
}
