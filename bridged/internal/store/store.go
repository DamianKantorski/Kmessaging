// Package store keeps what a Matrix homeserver would keep for the bridge:
// rooms, their state, members and the timeline of events, so the app can
// list chats and scroll history without the network. One store per network.
package store

import (
	"context"
	"database/sql"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"

	_ "github.com/mattn/go-sqlite3"
)

const schema = `
CREATE TABLE IF NOT EXISTS room (
	id         TEXT PRIMARY KEY,
	portal_id  TEXT NOT NULL DEFAULT '',
	receiver   TEXT NOT NULL DEFAULT '',
	name       TEXT NOT NULL DEFAULT '',
	topic      TEXT NOT NULL DEFAULT '',
	avatar     TEXT NOT NULL DEFAULT '',
	is_dm      INTEGER NOT NULL DEFAULT 0,
	dm_user    TEXT NOT NULL DEFAULT '',
	last_ts    INTEGER NOT NULL DEFAULT 0,
	read_upto  INTEGER NOT NULL DEFAULT 0,
	unread     INTEGER NOT NULL DEFAULT 0,
	marked_unread INTEGER NOT NULL DEFAULT 0,
	muted_until INTEGER NOT NULL DEFAULT 0,
	tags       TEXT NOT NULL DEFAULT '',
	deleted    INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS member (
	room_id TEXT NOT NULL,
	user_id TEXT NOT NULL,
	membership TEXT NOT NULL DEFAULT 'join',
	name    TEXT NOT NULL DEFAULT '',
	avatar  TEXT NOT NULL DEFAULT '',
	read_ts INTEGER NOT NULL DEFAULT 0,
	PRIMARY KEY (room_id, user_id)
);
CREATE TABLE IF NOT EXISTS profile (
	user_id TEXT PRIMARY KEY,
	name    TEXT NOT NULL DEFAULT '',
	avatar  TEXT NOT NULL DEFAULT ''
);
CREATE TABLE IF NOT EXISTS event (
	seq      INTEGER PRIMARY KEY AUTOINCREMENT,
	id       TEXT NOT NULL UNIQUE,
	room_id  TEXT NOT NULL,
	sender   TEXT NOT NULL,
	ts       INTEGER NOT NULL,
	type     TEXT NOT NULL,
	content  TEXT NOT NULL,
	relates  TEXT NOT NULL DEFAULT '',
	rel_type TEXT NOT NULL DEFAULT '',
	edited   TEXT NOT NULL DEFAULT '',
	redacted INTEGER NOT NULL DEFAULT 0,
	status   TEXT NOT NULL DEFAULT '',
	error    TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS event_room_ts ON event (room_id, ts, seq);
CREATE INDEX IF NOT EXISTS event_relates ON event (relates);
CREATE TABLE IF NOT EXISTS media (
	uri  TEXT PRIMARY KEY,
	path TEXT NOT NULL,
	name TEXT NOT NULL DEFAULT '',
	mime TEXT NOT NULL DEFAULT '',
	size INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS kv (
	key   TEXT PRIMARY KEY,
	value TEXT NOT NULL
);
-- messages the user starred (WhatsApp); the network keeps them too
CREATE TABLE IF NOT EXISTS starred (
	event_id TEXT PRIMARY KEY
);
`

type Store struct {
	db *sql.DB
	mu sync.Mutex // one writer; SQLite serializes anyway, this keeps read-modify-write steps whole
}

func Open(path string) (*Store, error) {
	db, err := sql.Open("sqlite3", "file:"+path+"?_journal_mode=WAL&_foreign_keys=on&_busy_timeout=5000&_txlock=immediate")
	if err != nil {
		return nil, err
	}
	db.SetMaxOpenConns(1)
	if _, err = db.Exec(schema); err != nil {
		db.Close()
		return nil, fmt.Errorf("schema: %w", err)
	}
	if err = addBlocked(db); err != nil {
		db.Close()
		return nil, fmt.Errorf("schema: %w", err)
	}
	return &Store{db: db}, nil
}

// addBlocked: a column that came in 0.11. Looked for and added in one
// transaction, so that of two at once one finds it there
func addBlocked(db *sql.DB) error {
	tx, err := db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	var has int
	if err = tx.QueryRow(`SELECT COUNT(*) FROM pragma_table_info('room') WHERE name = 'blocked'`).Scan(&has); err != nil || has > 0 {
		return err
	}
	if _, err = tx.Exec(`ALTER TABLE room ADD COLUMN blocked INTEGER NOT NULL DEFAULT 0`); err != nil {
		return err
	}
	return tx.Commit()
}

func (s *Store) Close() error { return s.db.Close() }

// ---- rooms ----

type Room struct {
	ID           string `json:"id"`
	PortalID     string `json:"-"`
	Receiver     string `json:"-"`
	Name         string `json:"name"`
	Topic        string `json:"topic,omitempty"`
	Avatar       string `json:"avatar,omitempty"`
	IsDM         bool   `json:"is_dm"`
	DMUser       string `json:"dm_user,omitempty"`
	LastTS       int64  `json:"last_ts"`
	ReadUpto     int64  `json:"read_upto"`
	Unread       int    `json:"unread"`
	MarkedUnread bool   `json:"marked_unread"`
	MutedUntil   int64  `json:"muted_until"`
	Tags         string `json:"tags,omitempty"`
	// the person of this direct chat is blocked on the network
	Blocked bool `json:"blocked,omitempty"`
}

const roomCols = `id, portal_id, receiver, name, topic, avatar, is_dm, dm_user, last_ts, read_upto, unread, marked_unread, muted_until, tags, blocked`

func scanRoom(row interface{ Scan(...any) error }) (*Room, error) {
	var r Room
	var dm, mu, blocked int
	err := row.Scan(&r.ID, &r.PortalID, &r.Receiver, &r.Name, &r.Topic, &r.Avatar, &dm, &r.DMUser, &r.LastTS, &r.ReadUpto, &r.Unread, &mu, &r.MutedUntil, &r.Tags, &blocked)
	r.IsDM, r.MarkedUnread, r.Blocked = dm != 0, mu != 0, blocked != 0
	return &r, err
}

func (s *Store) CreateRoom(ctx context.Context, r *Room) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `INSERT INTO room (id, portal_id, receiver, name, topic, avatar, is_dm, dm_user, last_ts)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
		ON CONFLICT (id) DO UPDATE SET deleted = 0`,
		r.ID, r.PortalID, r.Receiver, r.Name, r.Topic, r.Avatar, b2i(r.IsDM), r.DMUser, r.LastTS)
	return err
}

func (s *Store) Room(ctx context.Context, id string) (*Room, error) {
	r, err := scanRoom(s.db.QueryRowContext(ctx, `SELECT `+roomCols+` FROM room WHERE id = ? AND deleted = 0`, id))
	if errors.Is(err, sql.ErrNoRows) {
		return nil, nil
	}
	return r, err
}

func (s *Store) Rooms(ctx context.Context) ([]*Room, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT `+roomCols+` FROM room WHERE deleted = 0 ORDER BY last_ts DESC`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var out []*Room
	for rows.Next() {
		r, err := scanRoom(rows)
		if err != nil {
			return nil, err
		}
		out = append(out, r)
	}
	return out, rows.Err()
}

// SetRoomField sets one plain column (name, topic, avatar, dm_user, tags...)
func (s *Store) SetRoomField(ctx context.Context, id, field string, value any) error {
	switch field {
	case "name", "topic", "avatar", "dm_user", "tags", "is_dm", "muted_until", "marked_unread", "portal_id", "receiver", "blocked":
	default:
		return fmt.Errorf("no room field %q", field)
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `UPDATE room SET `+field+` = ? WHERE id = ?`, value, id)
	return err
}

// SetBlocked: these rooms' people are blocked, and nobody else
func (s *Store) SetBlocked(ctx context.Context, rooms []string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return err
	}
	defer tx.Rollback()
	if _, err = tx.ExecContext(ctx, `UPDATE room SET blocked = 0 WHERE blocked != 0`); err != nil {
		return err
	}
	for _, id := range rooms {
		if _, err = tx.ExecContext(ctx, `UPDATE room SET blocked = 1 WHERE id = ?`, id); err != nil {
			return err
		}
	}
	return tx.Commit()
}

func (s *Store) DeleteRoom(ctx context.Context, id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `UPDATE room SET deleted = 1 WHERE id = ?`, id)
	return err
}

// MarkRead moves the read marker to ts and recounts the unread messages
func (s *Store) MarkRead(ctx context.Context, roomID string, ts int64, me string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return err
	}
	if _, err = tx.ExecContext(ctx, `UPDATE room SET read_upto = MAX(read_upto, ?), marked_unread = 0 WHERE id = ?`, ts, roomID); err != nil {
		_ = tx.Rollback()
		return err
	}
	if err = recountTx(ctx, tx, roomID, me); err != nil {
		_ = tx.Rollback()
		return err
	}
	return tx.Commit()
}

func (s *Store) recountLocked(ctx context.Context, roomID, me string) error {
	_, err := s.db.ExecContext(ctx, `UPDATE room SET unread = (
		SELECT COUNT(*) FROM event e WHERE e.room_id = room.id AND e.ts > room.read_upto AND e.sender != ?
		  AND e.type IN ('m.room.message', 'm.sticker') AND e.rel_type != 'm.replace' AND e.redacted = 0
	) WHERE id = ?`, me, roomID)
	return err
}

func recountTx(ctx context.Context, tx *sql.Tx, roomID, me string) error {
	_, err := tx.ExecContext(ctx, `UPDATE room SET unread = (
		SELECT COUNT(*) FROM event e WHERE e.room_id = room.id AND e.ts > room.read_upto AND e.sender != ?
		  AND e.type IN ('m.room.message', 'm.sticker') AND e.rel_type != 'm.replace' AND e.redacted = 0
	) WHERE id = ?`, me, roomID)
	return err
}

// ---- members and profiles ----

type Member struct {
	UserID     string `json:"user_id"`
	Membership string `json:"membership"`
	Name       string `json:"name"`
	Avatar     string `json:"avatar,omitempty"`
	ReadTS     int64  `json:"read_ts,omitempty"`
}

func (s *Store) SetMember(ctx context.Context, roomID string, m *Member) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `INSERT INTO member (room_id, user_id, membership, name, avatar) VALUES (?, ?, ?, ?, ?)
		ON CONFLICT (room_id, user_id) DO UPDATE SET membership = excluded.membership,
			name = CASE WHEN excluded.name != '' THEN excluded.name ELSE member.name END,
			avatar = CASE WHEN excluded.avatar != '' THEN excluded.avatar ELSE member.avatar END`,
		roomID, m.UserID, m.Membership, m.Name, m.Avatar)
	return err
}

func (s *Store) Members(ctx context.Context, roomID string) ([]*Member, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT m.user_id, m.membership,
			CASE WHEN m.name != '' THEN m.name ELSE COALESCE(p.name, '') END,
			CASE WHEN m.avatar != '' THEN m.avatar ELSE COALESCE(p.avatar, '') END, m.read_ts
		FROM member m LEFT JOIN profile p ON p.user_id = m.user_id WHERE m.room_id = ?`, roomID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var out []*Member
	for rows.Next() {
		var m Member
		if err := rows.Scan(&m.UserID, &m.Membership, &m.Name, &m.Avatar, &m.ReadTS); err != nil {
			return nil, err
		}
		out = append(out, &m)
	}
	return out, rows.Err()
}

func (s *Store) Member(ctx context.Context, roomID, userID string) (*Member, error) {
	var m Member
	err := s.db.QueryRowContext(ctx, `SELECT m.user_id, m.membership,
			CASE WHEN m.name != '' THEN m.name ELSE COALESCE(p.name, '') END,
			CASE WHEN m.avatar != '' THEN m.avatar ELSE COALESCE(p.avatar, '') END, m.read_ts
		FROM member m LEFT JOIN profile p ON p.user_id = m.user_id WHERE m.room_id = ? AND m.user_id = ?`,
		roomID, userID).Scan(&m.UserID, &m.Membership, &m.Name, &m.Avatar, &m.ReadTS)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, nil
	}
	return &m, err
}

// SetMemberRead records how far a member (a ghost) has read
func (s *Store) SetMemberRead(ctx context.Context, roomID, userID string, ts int64) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `INSERT INTO member (room_id, user_id, read_ts) VALUES (?, ?, ?)
		ON CONFLICT (room_id, user_id) DO UPDATE SET read_ts = MAX(member.read_ts, excluded.read_ts)`, roomID, userID, ts)
	return err
}

func (s *Store) SetProfile(ctx context.Context, userID string, name, avatar *string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if _, err := s.db.ExecContext(ctx, `INSERT INTO profile (user_id) VALUES (?) ON CONFLICT DO NOTHING`, userID); err != nil {
		return err
	}
	if name != nil {
		if _, err := s.db.ExecContext(ctx, `UPDATE profile SET name = ? WHERE user_id = ?`, *name, userID); err != nil {
			return err
		}
	}
	if avatar != nil {
		if _, err := s.db.ExecContext(ctx, `UPDATE profile SET avatar = ? WHERE user_id = ?`, *avatar, userID); err != nil {
			return err
		}
	}
	return nil
}

func (s *Store) Profile(ctx context.Context, userID string) (name, avatar string) {
	_ = s.db.QueryRowContext(ctx, `SELECT name, avatar FROM profile WHERE user_id = ?`, userID).Scan(&name, &avatar)
	return
}

// ---- events ----

type Event struct {
	Seq      int64           `json:"seq"` // the order of messages of one moment
	ID       string          `json:"id"`
	RoomID   string          `json:"room"`
	Sender   string          `json:"sender"`
	TS       int64           `json:"ts"`
	Type     string          `json:"type"`
	Content  json.RawMessage `json:"content"`
	Relates  string          `json:"relates,omitempty"`
	RelType  string          `json:"rel_type,omitempty"`
	Edited   json.RawMessage `json:"edited,omitempty"`
	Redacted bool            `json:"redacted,omitempty"`
	Status   string          `json:"status,omitempty"`
	Error    string          `json:"error,omitempty"`
}

const eventCols = `seq, id, room_id, sender, ts, type, content, relates, rel_type, edited, redacted, status, error`

func scanEvent(row interface{ Scan(...any) error }) (*Event, error) {
	var e Event
	var content, edited string
	var red int
	err := row.Scan(&e.Seq, &e.ID, &e.RoomID, &e.Sender, &e.TS, &e.Type, &content, &e.Relates, &e.RelType, &edited, &red, &e.Status, &e.Error)
	e.Content = json.RawMessage(content)
	if edited != "" {
		e.Edited = json.RawMessage(edited)
	}
	e.Redacted = red != 0
	return &e, err
}

// AddEvent stores a new event; a known id is ignored (returns false)
func (s *Store) AddEvent(ctx context.Context, e *Event, me string) (bool, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return false, err
	}
	res, err := tx.ExecContext(ctx, `INSERT INTO event (id, room_id, sender, ts, type, content, relates, rel_type, status)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT (id) DO NOTHING`,
		e.ID, e.RoomID, e.Sender, e.TS, e.Type, string(e.Content), e.Relates, e.RelType, e.Status)
	if err != nil {
		_ = tx.Rollback()
		return false, err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		_ = tx.Rollback()
		return false, nil
	}
	if e.Type == "m.room.message" || e.Type == "m.sticker" {
		if e.RelType != "m.replace" {
			if _, err = tx.ExecContext(ctx, `UPDATE room SET last_ts = MAX(last_ts, ?) WHERE id = ?`, e.TS, e.RoomID); err != nil {
				_ = tx.Rollback()
				return false, err
			}
		}
		if err = recountTx(ctx, tx, e.RoomID, me); err != nil {
			_ = tx.Rollback()
			return false, err
		}
	}
	if err = tx.Commit(); err != nil {
		return false, err
	}
	return true, nil
}

func (s *Store) Event(ctx context.Context, id string) (*Event, error) {
	e, err := scanEvent(s.db.QueryRowContext(ctx, `SELECT `+eventCols+` FROM event WHERE id = ?`, id))
	if errors.Is(err, sql.ErrNoRows) {
		return nil, nil
	}
	return e, err
}

// what the edits of a deleted message said goes with it
const forgetEdits = `UPDATE event SET content = '{}' WHERE relates = ? AND rel_type = 'm.replace'`

// SetEdited puts the newest content of an edit on the original event; on a
// deleted one nothing, and the edit's own words go too
func (s *Store) SetEdited(ctx context.Context, id string, content json.RawMessage) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.ExecContext(ctx, `UPDATE event SET edited = ? WHERE id = ? AND redacted = 0`, string(content), id)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		_, err = s.db.ExecContext(ctx, forgetEdits, id)
	}
	return err
}

func (s *Store) SetRedacted(ctx context.Context, id, me string) (*Event, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return nil, err
	}
	if _, err = tx.ExecContext(ctx, `UPDATE event SET redacted = 1, content = '{}', edited = '' WHERE id = ?`, id); err != nil {
		_ = tx.Rollback()
		return nil, err
	}
	if _, err = tx.ExecContext(ctx, forgetEdits, id); err != nil {
		_ = tx.Rollback()
		return nil, err
	}
	e, err := scanEvent(tx.QueryRowContext(ctx, `SELECT `+eventCols+` FROM event WHERE id = ?`, id))
	if errors.Is(err, sql.ErrNoRows) {
		_ = tx.Rollback()
		return nil, nil
	}
	if err != nil {
		_ = tx.Rollback()
		return nil, err
	}
	if err = recountTx(ctx, tx, e.RoomID, me); err != nil {
		_ = tx.Rollback()
		return nil, err
	}
	if err = tx.Commit(); err != nil {
		return nil, err
	}
	return e, nil
}

// SetContent: a message's content as it should have been stored
func (s *Store) SetContent(ctx context.Context, id string, content json.RawMessage) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `UPDATE event SET content = ? WHERE id = ?`, string(content), id)
	return err
}

func (s *Store) SetStatus(ctx context.Context, id, status, errMsg string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `UPDATE event SET status = ?, error = ? WHERE id = ?`, status, errMsg, id)
	return err
}

// Requeue: a message that did not go out is being sent again, as of ts (its
// place in the chat moves there). Nil when it is not one: sent meanwhile,
// taken back, or already on its way (a second click)
func (s *Store) Requeue(ctx context.Context, id string, ts int64) (*Event, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.ExecContext(ctx, `UPDATE event SET status = 'sending', error = '', ts = ?
		WHERE id = ? AND status = 'failed' AND redacted = 0 AND type IN ('m.room.message', 'm.sticker') AND rel_type != 'm.replace'`, ts, id)
	if err != nil {
		return nil, err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return nil, nil
	}
	e, err := scanEvent(s.db.QueryRowContext(ctx, `SELECT `+eventCols+` FROM event WHERE id = ?`, id))
	if err != nil {
		return nil, err
	}
	_, err = s.db.ExecContext(ctx, `UPDATE room SET last_ts = MAX(last_ts, ?) WHERE id = ?`, ts, e.RoomID)
	return e, err
}

// FailInterrupted: what was still being sent when the daemon stopped did not
// go out, as far as anyone knows; it would say "sending" for good
func (s *Store) FailInterrupted(ctx context.Context, errMsg string) (int64, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.ExecContext(ctx, `UPDATE event SET status = 'failed', error = ? WHERE status = 'sending'`, errMsg)
	if err != nil {
		return 0, err
	}
	return res.RowsAffected()
}

// History: the timeline events (messages and stickers, not their reactions
// or edits) older than (beforeTS, beforeSeq), newest first
func (s *Store) History(ctx context.Context, roomID string, beforeTS, beforeSeq int64, limit int) ([]*Event, error) {
	if beforeTS <= 0 {
		beforeTS = time.Now().Add(100 * 365 * 24 * time.Hour).UnixMilli()
	}
	if beforeSeq <= 0 {
		beforeSeq = 1 << 62
	}
	rows, err := s.db.QueryContext(ctx, `SELECT `+eventCols+` FROM event
		WHERE room_id = ? AND type IN ('m.room.message', 'm.sticker') AND rel_type != 'm.replace'
		  AND (ts < ? OR (ts = ? AND seq < ?))
		ORDER BY ts DESC, seq DESC LIMIT ?`, roomID, beforeTS, beforeTS, beforeSeq, limit)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var out []*Event
	for rows.Next() {
		e, err := scanEvent(rows)
		if err != nil {
			return nil, err
		}
		out = append(out, e)
	}
	return out, rows.Err()
}

// LastMessage: the newest timeline event of a room, for the chat list preview
func (s *Store) LastMessage(ctx context.Context, roomID string) (*Event, error) {
	list, err := s.History(ctx, roomID, 0, 0, 1)
	if err != nil || len(list) == 0 {
		return nil, err
	}
	return list[0], nil
}

// LastKept: the newest that has not been deleted, for a list without the
// marks of deleted ones
func (s *Store) LastKept(ctx context.Context, roomID string) (*Event, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT `+eventCols+` FROM event
		WHERE room_id = ? AND type IN ('m.room.message', 'm.sticker') AND rel_type != 'm.replace' AND redacted = 0
		ORDER BY ts DESC, seq DESC LIMIT 1`, roomID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	if !rows.Next() {
		return nil, rows.Err()
	}
	return scanEvent(rows)
}

type Reaction struct {
	Key     string   `json:"key"`
	Count   int      `json:"count"`
	Me      bool     `json:"me"`
	Senders []string `json:"senders,omitempty"`
}

// Reactions to one event, grouped by key
func (s *Store) Reactions(ctx context.Context, eventID, me string) ([]*Reaction, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT content, sender FROM event
		WHERE relates = ? AND type = 'm.reaction' AND redacted = 0 ORDER BY ts`, eventID)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	byKey := map[string]*Reaction{}
	var order []string
	for rows.Next() {
		var content, sender string
		if err := rows.Scan(&content, &sender); err != nil {
			return nil, err
		}
		var c struct {
			RelatesTo struct {
				Key string `json:"key"`
			} `json:"m.relates_to"`
		}
		_ = json.Unmarshal([]byte(content), &c)
		k := c.RelatesTo.Key
		r := byKey[k]
		if r == nil {
			r = &Reaction{Key: k}
			byKey[k] = r
			order = append(order, k)
		}
		r.Count++
		r.Senders = append(r.Senders, sender)
		if sender == me {
			r.Me = true
		}
	}
	out := make([]*Reaction, 0, len(order))
	for _, k := range order {
		out = append(out, byKey[k])
	}
	return out, rows.Err()
}

// MyReaction: the id of the user's own reaction with key on target, if any
func (s *Store) MyReaction(ctx context.Context, target, me, key string) (string, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT id, content FROM event
		WHERE relates = ? AND type = 'm.reaction' AND sender = ? AND redacted = 0`, target, me)
	if err != nil {
		return "", err
	}
	defer rows.Close()
	for rows.Next() {
		var id, content string
		if err := rows.Scan(&id, &content); err != nil {
			return "", err
		}
		var c struct {
			RelatesTo struct {
				Key string `json:"key"`
			} `json:"m.relates_to"`
		}
		_ = json.Unmarshal([]byte(content), &c)
		if c.RelatesTo.Key == key {
			return id, nil
		}
	}
	return "", rows.Err()
}

// Search: timeline events whose body contains text, newest first
func (s *Store) Search(ctx context.Context, roomID, text string, limit int) ([]*Event, error) {
	like := "%" + strings.NewReplacer("\\", "\\\\", "%", "\\%", "_", "\\_").Replace(text) + "%"
	rows, err := s.db.QueryContext(ctx, `SELECT `+eventCols+` FROM event
		WHERE room_id = ? AND type = 'm.room.message' AND rel_type != 'm.replace' AND redacted = 0
		  AND (json_extract(content, '$.body') LIKE ? ESCAPE '\'
		       OR (edited != '' AND json_extract(edited, '$.body') LIKE ? ESCAPE '\'))
		ORDER BY ts DESC LIMIT ?`, roomID, like, like, limit)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var out []*Event
	for rows.Next() {
		e, err := scanEvent(rows)
		if err != nil {
			return nil, err
		}
		out = append(out, e)
	}
	return out, rows.Err()
}

// ---- media ----

type Media struct {
	URI  string `json:"uri"`
	Path string `json:"path"`
	Name string `json:"name,omitempty"`
	Mime string `json:"mime,omitempty"`
	Size int64  `json:"size,omitempty"`
}

func (s *Store) PutMedia(ctx context.Context, m *Media) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `INSERT INTO media (uri, path, name, mime, size) VALUES (?, ?, ?, ?, ?)
		ON CONFLICT (uri) DO UPDATE SET path = excluded.path`, m.URI, m.Path, m.Name, m.Mime, m.Size)
	return err
}

func (s *Store) Media(ctx context.Context, uri string) (*Media, error) {
	var m Media
	err := s.db.QueryRowContext(ctx, `SELECT uri, path, name, mime, size FROM media WHERE uri = ?`, uri).
		Scan(&m.URI, &m.Path, &m.Name, &m.Mime, &m.Size)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, nil
	}
	return &m, err
}

// RebaseMedia points the media rows whose files are not under dir (the data
// folder was moved: the app going over from Kmessaging dev to Kmessaging or
// back takes the folder along) at the same file in dir, where it now is.
// Files are named by their hash, so the name alone finds them. Returns how
// many rows changed.
func (s *Store) RebaseMedia(ctx context.Context, dir string) (int, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT uri, path FROM media`)
	if err != nil {
		return 0, err
	}
	prefix := filepath.Clean(dir) + string(filepath.Separator)
	moved := map[string]string{}
	for rows.Next() {
		var uri, path string
		if err := rows.Scan(&uri, &path); err != nil {
			rows.Close()
			return 0, err
		}
		if path == "" || strings.HasPrefix(filepath.Clean(path), prefix) {
			continue
		}
		// (a path written on Windows: its separators whatever this system's)
		base := path[strings.LastIndexAny(path, `/\`)+1:]
		if base == "" {
			continue
		}
		if to := filepath.Join(dir, base); fileExists(to) {
			moved[uri] = to
		}
	}
	rows.Close()
	if err := rows.Err(); err != nil {
		return 0, err
	}
	if len(moved) == 0 {
		return 0, nil
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return 0, err
	}
	for uri, path := range moved {
		if _, err := tx.ExecContext(ctx, `UPDATE media SET path = ? WHERE uri = ?`, path, uri); err != nil {
			tx.Rollback()
			return 0, err
		}
	}
	return len(moved), tx.Commit()
}

func fileExists(path string) bool {
	st, err := os.Stat(path)
	return err == nil && !st.IsDir()
}

// ---- kv ----

func (s *Store) Get(ctx context.Context, key string) string {
	var v string
	_ = s.db.QueryRowContext(ctx, `SELECT value FROM kv WHERE key = ?`, key).Scan(&v)
	return v
}

func (s *Store) Set(ctx context.Context, key, value string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.ExecContext(ctx, `INSERT INTO kv (key, value) VALUES (?, ?) ON CONFLICT (key) DO UPDATE SET value = excluded.value`, key, value)
	return err
}

func b2i(b bool) int {
	if b {
		return 1
	}
	return 0
}

// Person: a profile from the profile table
type Person struct {
	UserID string
	Name   string
	Avatar string
}

// People: every profile with a name whose user id starts with prefix
func (s *Store) People(ctx context.Context, prefix string) ([]*Person, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT user_id, name, avatar FROM profile
		WHERE name != '' AND substr(user_id, 1, ?) = ?`, len(prefix), prefix)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var out []*Person
	for rows.Next() {
		var p Person
		if err := rows.Scan(&p.UserID, &p.Name, &p.Avatar); err != nil {
			return nil, err
		}
		out = append(out, &p)
	}
	return out, rows.Err()
}

// DMRooms: user id -> the id of the direct chat with them
func (s *Store) DMRooms(ctx context.Context) (map[string]string, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT dm_user, id FROM room WHERE is_dm = 1 AND deleted = 0 AND dm_user != ''`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := map[string]string{}
	for rows.Next() {
		var user, room string
		if err := rows.Scan(&user, &room); err != nil {
			return nil, err
		}
		out[user] = room
	}
	return out, rows.Err()
}

// SetStarred marks a message starred or not
func (s *Store) SetStarred(ctx context.Context, eventID string, starred bool) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	var err error
	if starred {
		_, err = s.db.ExecContext(ctx, `INSERT INTO starred (event_id) VALUES (?) ON CONFLICT DO NOTHING`, eventID)
	} else {
		_, err = s.db.ExecContext(ctx, `DELETE FROM starred WHERE event_id = ?`, eventID)
	}
	return err
}

func (s *Store) Starred(ctx context.Context, eventID string) bool {
	var n int
	_ = s.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM starred WHERE event_id = ?`, eventID).Scan(&n)
	return n > 0
}

// DeleteEvent takes a message out of the store (deleted for me): it, its
// reactions and edits, and its star; the room's count follows
func (s *Store) DeleteEvent(ctx context.Context, id, me string) (*Event, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return nil, err
	}
	e, err := scanEvent(tx.QueryRowContext(ctx, `SELECT `+eventCols+` FROM event WHERE id = ?`, id))
	if errors.Is(err, sql.ErrNoRows) {
		_ = tx.Rollback()
		return nil, nil
	} else if err != nil {
		_ = tx.Rollback()
		return nil, err
	}
	for _, q := range []string{`DELETE FROM event WHERE relates = ?`, `DELETE FROM event WHERE id = ?`, `DELETE FROM starred WHERE event_id = ?`} {
		if _, err = tx.ExecContext(ctx, q, id); err != nil {
			_ = tx.Rollback()
			return nil, err
		}
	}
	if err = recountTx(ctx, tx, e.RoomID, me); err != nil {
		_ = tx.Rollback()
		return nil, err
	}
	return e, tx.Commit()
}
