# Kmessaging patch set — validation checklist

This patch set is intended to be applied on top of the supplied `dev` snapshot.
It does not change the protobuf schema, service names, QML-facing message shape,
or the JSON-lines protocol.

## Build and automated tests

### C++ / Qt

```sh
cmake -S . -B build -G Ninja -DKMESSAGING_DEV=ON
cmake --build build
```

Run the application from the build directory and check the bridge daemon is
started/reconnected as before. The build needs the same KDE/Qt dependencies as
the project (including ECM >= 6.0).

### Go bridge daemon

```sh
cd bridged
go test ./...
go test -race ./internal/api ./internal/store
```

New tests:
- `internal/api`: concurrent enqueue and client close must not panic or race;
- `internal/store`: event insertion, unread/last-message counters, read marker,
  and duplicate event handling.

The repository currently declares Go 1.26.0 or newer in `bridged/go.mod`.

## Manual regression plan

1. **Daemon transport and concurrency**
   - Start the app and daemon; open multiple bridge accounts.
   - Send messages while history, search, typing and read updates are active.
   - Disconnect the app socket while requests are in flight; reconnect.
   - Simulate a client that stops reading; verify only that client is dropped.
   - Verify malformed JSON and a line larger than 16 MiB are logged/rejected.
   - Verify an unanswered request is completed with a timeout after 30 seconds
     (except `login_wait`, which waits for the QR scan or phone approval).
2. **Login process lifecycle**
   - Exercise user-input, cookie, QR/display-and-wait, successful, failed and
     cancelled login flows.
   - Submit twice rapidly; call wait twice; submit while waiting; cancel while
     waiting. There should be one active operation and no stale step update.
3. **Telegram message conversion**
   - Compare text, formatted entities, photo, video, animation, video note,
     voice, audio, document, sticker, animated emoji, poll and system messages.
   - Confirm captions, replies, reactions, outgoing status and unsupported
     message fallback are unchanged. Existing table-driven preview and method
     dispatch remain the preferred pattern; the heterogeneous body conversion
     chain is deliberately not mechanically flattened.
4. **Service routing**
   - Verify `tg:` IDs route to Telegram, bridge-prefixed IDs route to their
     configured bridge, unprefixed legacy IDs route to WhatsApp, and unknown
     colon-prefixed IDs return unavailable instead of being misrouted.
5. **Link previews**
   - Check modes 0/1/2, known-site allowlist, YouTube oEmbed, OG page metadata,
     image thumbnails, cache reload and corrupt/missing thumbnail files.
   - Confirm redirects are followed only after each target passes the same
     check (at most 5 hops), and literal loopback/private/link-local IPs plus
     local hostname suffixes are rejected, also as a redirect target.
   - Note: hostname DNS resolution is still delegated to Qt's network stack;
     this patch does not claim to eliminate DNS-rebinding to private addresses.
6. **View and protobuf conversion**
   - Switch service/chat while disconnected and during an active subscription;
     ensure old rows/readiness are not shown as current.
   - Test signed/unsigned boundary values, fractional/non-finite doubles, and
     uint64 values supplied as decimal strings. Large identifiers should remain
     strings in QML-facing models.
7. **End-to-end / profiling**
   - Run all service types, reconnects, long histories and high-volume media.
   - Confirm preview requests are queued above the eight-request concurrency
     limit and that only delegates containing the completed URL are refreshed.
   - Compare memory/CPU before and after; profile before attempting further UI
     splits.

## Important implementation notes

- SQLite's existing `event_room_ts` index is retained; no redundant index was
  added because the existing query plan already uses it for history/search.
- The C++ build and Go tests must be run on the target development environment.

## Adjustments made while applying (on top of the patch)

- `linkpreviews.h`: the queue members (`m_queue`, `m_queued`) the patch uses
  but didn't declare.
- Link previews follow redirects through `LinkPreviews::get()`, validating
  each target with `safePreviewUrl()`. Refusing every redirect broke previews
  for http→https, `wikipedia.org`→`en.wikipedia.org`, short links and the like.
- `BridgedConnection::request`: no 30 s timeout for `login_wait`, which
  legitimately waits minutes; a timeout there failed the login page while the
  daemon was still waiting, and the real answer was then dropped.
- `pbconvert`: a fractional number for an integer field is truncated, as
  before, instead of leaving the field unset; non-finite and out-of-range
  values are still refused.
- `Service::nameForId`: only an unknown lowercase prefix (`^[a-z][a-z0-9_-]*:`)
  counts as another network. WhatsApp JIDs can contain a colon (a device:
  `48600111222:12@s.whatsapp.net`) and must still go to WhatsApp.
