//go:build !windows

package datalock

import (
	"errors"
	"os"
	"syscall"
)

func take(path string) (*os.File, error) {
	// (Go opens files close-on-exec: a program the app starts won't keep it)
	f, err := os.OpenFile(path, os.O_CREATE|os.O_RDWR, 0o600)
	if err != nil {
		return nil, err
	}
	if err = syscall.Flock(int(f.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
		_ = f.Close()
		if errors.Is(err, syscall.EWOULDBLOCK) {
			return nil, ErrInUse
		}
		return nil, err
	}
	return f, nil
}
