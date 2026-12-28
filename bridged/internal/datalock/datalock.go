// Package datalock keeps a data folder to one bridge at a time. The system
// lets the lock go when its process ends, however it ends.
package datalock

import (
	"errors"
	"os"
)

var ErrInUse = errors.New("the data folder is in use by another bridge")

type Lock struct{ f *os.File }

// Take the lock, or ErrInUse
func Take(path string) (*Lock, error) {
	f, err := take(path)
	if err != nil {
		return nil, err
	}
	return &Lock{f}, nil
}

func (l *Lock) Release() { _ = l.f.Close() }
