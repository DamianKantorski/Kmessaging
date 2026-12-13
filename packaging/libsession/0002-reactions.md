# Pull request for libsession (formerly libsession-util): emoji reactions in the client

`0002-reactions.patch` is a commit for libsession's `dev` branch (on
049be2908b942d538ac9351523a465ba6713f3c8), meant to be offered upstream.
Kmessaging applies it until upstream has reactions of its own.

To open the PR from a fork of session-foundation/libsession (the repository
libsession-util was renamed to; the old address redirects):

```fish
git clone https://github.com/<you>/libsession && cd libsession
git checkout -b client-reactions 049be2908b942d538ac9351523a465ba6713f3c8
git am path/to/Kmessaging/packaging/libsession/0002-reactions.patch
git commit --amend --reset-author --no-edit   # as yourself
git push -u origin client-reactions
```

Before pushing, run their formatter (`.clang-format`, the version their CI
uses) over the changed lines, and their full test suite.

---

## Title

client: emoji reactions

## Description

A `DataMessage.reaction` arriving today carries no body and no attachments,
so `Client` drops it before anything is stored. Reactions from Session's
other clients are lost, and `message_raw_content` cannot bring them back
later, because nothing reaches it.

This adds reactions to the client:

- **Storage**: a `reactions` table (migration `008_reactions`,
  `full_schema.sql` in step). A reaction addresses its target the way the wire
  does (author, sigTimestamp, msgId where set) and is resolved on read, as a
  reply's quote is, because a reaction can arrive before its message. A
  reaction taken back stays as `reacted = 0`, and the latest sigTimestamp
  wins, so adds and removes arriving out of order settle on the newest.
- **Reading**: `Message::reactions` holds one `Reaction` per emoji: the emoji,
  the reactors earliest first, and whether we are one of them. It is empty for
  a deleted message, and loaded for a whole page in one query, like
  attachments.
- **Sending**: `Client::react` / `Client::unreact(message_id, emoji)` record
  the change at once and report it through `messages_updated`. They then send
  it to the recipient and, with `syncTarget`, to our own swarm. Like an unsend
  request, the sends are not tracked. They return false for a missing or
  deleted message, and for a change that changes nothing (so nothing is sent
  twice).
- **Receiving**: reactions, including ours from another device, are stored
  only into an existing conversation (a stranger's reaction opens no message
  request) and never from a blocked account. Each is reported as an update to
  the message(s) it names.
- `clear_messages` (delete-before) also removes the reactions it cuts off.

Open questions for review:

- No callback of its own, and no notification, for a reaction to one of our
  messages. A client sees it as `messages_updated`. A `reaction_added` handler
  may be wanted for "X reacted 👍 to your message".
- One reactor may hold several emoji on a message, as Session Desktop and the
  mobile apps allow. There is no per-reactor limit.
- Emoji are capped at 64 bytes (`Client::MAX_REACTION_BYTES`) and not checked
  against a list.
- DMs only, like `send_message`.

Tests: `tests/test_client/reactions.cpp` (11 cases). The whole `testAll` suite
passes (528 cases).
