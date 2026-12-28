// libkmbridge: the bridge as a library with four C functions (kmbridge.h).
//
//	go build -buildmode=c-shared -o libkmbridge.so ./cmd/libkmbridge
//
// SPDX-License-Identifier: AGPL-3.0-or-later
package main

/*
#define KMB_NO_PROTOTYPES
#include <stdlib.h>
#include "kmbridge.h"

static inline void kmb_call(kmb_callback f, void *context, const void *data, int32_t size)
{
	f(context, (const uint8_t *)data, size);
}
*/
import "C"

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"runtime/debug"
	"sync"
	"time"
	"unsafe"

	"github.com/DamianKantorski/kmessaging/bridged/internal/core"
)

type config struct {
	core.Options
	CrashFile string `json:"crash_file"`
}

var (
	mu     sync.Mutex
	bridge *core.Bridge
	last   int64
)

//export kmb_abi_version
func kmb_abi_version() C.int32_t { return C.KMB_ABI }

//export kmb_start
func kmb_start(data *C.uint8_t, size C.int32_t, callback C.kmb_callback, context unsafe.Pointer) C.int64_t {
	var cfg config
	if data == nil || size <= 0 || callback == nil ||
		json.Unmarshal(C.GoBytes(unsafe.Pointer(data), C.int(size)), &cfg) != nil || cfg.DataDir == "" {
		return C.KMB_BAD_CONFIG
	}
	mu.Lock()
	defer mu.Unlock()
	if bridge != nil {
		return C.KMB_IN_USE
	}
	if cfg.CrashFile != "" {
		// a panic ends the app too: what it was is kept for the app to show
		if f, err := os.OpenFile(cfg.CrashFile, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o600); err == nil {
			_ = debug.SetCrashOutput(f, debug.CrashOptions{})
			_ = f.Close()
		}
	}
	b, err := core.Open(cfg.Options)
	if errors.Is(err, core.ErrInUse) {
		return C.KMB_IN_USE
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "kmbridge:", err)
		return C.KMB_ERROR
	}
	b.Start(func(raw []byte) {
		// (Go memory without pointers may be lent to C for the call)
		C.kmb_call(callback, context, unsafe.Pointer(unsafe.SliceData(raw)), C.int32_t(len(raw)))
	})
	bridge = b
	last++
	return C.int64_t(last)
}

func running(handle C.int64_t) *core.Bridge {
	mu.Lock()
	defer mu.Unlock()
	if int64(handle) != last {
		return nil
	}
	return bridge
}

//export kmb_send
func kmb_send(handle C.int64_t, data *C.uint8_t, size C.int32_t) C.int32_t {
	b := running(handle)
	if b == nil {
		return C.KMB_BAD_HANDLE
	}
	if data == nil || size <= 0 {
		return C.KMB_ERROR
	}
	b.Send(C.GoBytes(unsafe.Pointer(data), C.int(size)))
	return C.KMB_OK
}

//export kmb_stop
func kmb_stop(handle C.int64_t) C.int32_t {
	b := running(handle)
	if b == nil {
		return C.KMB_BAD_HANDLE
	}
	ended := b.Stop(12 * time.Second)
	mu.Lock()
	bridge = nil
	mu.Unlock()
	if !ended {
		return C.KMB_TIMEOUT
	}
	return C.KMB_OK
}

func main() {}
