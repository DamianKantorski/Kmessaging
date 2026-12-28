/* The bridge (WhatsApp, Messenger, Instagram, Signal) as a library: all an app
 * needs to know of it. It knows as little of the app: bytes in, bytes out, no
 * types of any language or toolkit.
 *
 * Every message is one JSON object in UTF-8, without a closing zero:
 *   asked   {"id": 7, "method": "send", "params": {...}}
 *   reply   {"id": 7, "result": {...}} or {"id": 7, "error": {"code", "message"}}
 *   update  {"update": "event", "network": "whatsapp", ...}
 * The first one is {"update": "ready", "api": <revision>}. New methods come
 * with a new revision there; this interface stays.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef KMBRIDGE_H
#define KMBRIDGE_H

#include <stdint.h>

/* raised when a function below changes */
#define KMB_ABI 1

#define KMB_OK 0
#define KMB_ERROR (-1)      /* anything else; the log says what */
#define KMB_BAD_CONFIG (-2) /* not JSON, or no data_dir in it */
#define KMB_IN_USE (-3)     /* another bridge has this data folder */
#define KMB_BAD_HANDLE (-4) /* not running */
#define KMB_TIMEOUT (-5)    /* stopping took too long; nothing more is called */

/* One message from the bridge. data is good only until it returns. It comes on
 * a thread of the bridge's own, one call at a time and in order; it must return
 * soon and may call kmb_send, but not kmb_stop. */
typedef void (*kmb_callback)(void *context, const uint8_t *data, int32_t size);

#ifndef KMB_NO_PROTOTYPES
#ifdef __cplusplus
extern "C" {
#endif

int32_t kmb_abi_version(void);

/* config: {"data_dir": "/absolute", "version": "0.10.0", "crash_file": "...",
 * "demo": false, "debug": false}. crash_file, if given, gets what Go says when
 * it dies (it takes the process with it). A handle above zero, or a KMB_ error;
 * one bridge at a time. Returns at once: the networks start behind it. */
int64_t kmb_start(const uint8_t *config, int32_t size, kmb_callback callback, void *context);

/* Never waits; the bytes are copied. */
int32_t kmb_send(int64_t handle, const uint8_t *data, int32_t size);

/* Waits until all is saved and closed, some seconds at most. No callback runs
 * once it has returned. */
int32_t kmb_stop(int64_t handle);

#ifdef __cplusplus
}
#endif
#endif
#endif
