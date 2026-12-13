# Pull request for libsession: unsend requests to our own devices

`0003-unsend-to-own-devices.patch` is a commit for libsession's `dev` branch
(049be2908b942d538ac9351523a465ba6713f3c8). It stands on its own: it applies
without `0002-reactions.patch`, so it can go in as a separate PR.

```fish
git checkout -b unsend-own-swarm 049be2908b942d538ac9351523a465ba6713f3c8
git am path/to/Kmessaging/packaging/libsession/0003-unsend-to-own-devices.patch
git commit --amend --reset-author --no-edit
```

---

## Title

client: send unsend requests to our own swarm too

## Description

`delete_message_everywhere` sends its `UnsendRequest` only to the recipient,
and deletes our own swarm's copy of the message. That keeps the message away
from devices of ours that have not fetched it yet. A device that already has
it, such as the phone the conversation was read on, keeps it: nothing tells it
otherwise.

Seen with Session for iOS linked to the same account. A message deleted for
everyone from a libsession client stays on the phone. Deleting for everyone on
the phone removes it from the libsession client, because the phone sends the
request to its own swarm as well, and `_on_unsend_request` honours a request
from ourselves.

The request now goes to the recipient and to our own swarm. For a note to
self, whose only swarm is our own, it goes there once (before, it was not sent
at all).

Tests: two cases in `tests/test_client/receiving.cpp` check where the
requests are stored. The `[client]` tests pass.
