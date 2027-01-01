package api

import (
	"context"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sync"
	"time"

	"github.com/rs/zerolog"
	"go.mau.fi/util/dbutil"
	_ "go.mau.fi/util/dbutil/litestream"
	"gopkg.in/yaml.v3"

	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/bridgeconfig"
	"maunium.net/go/mautrix/bridgev2/commands"
	"maunium.net/go/mautrix/bridgev2/networkid"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
	"github.com/DamianKantorski/kmessaging/bridged/internal/store"
	"github.com/DamianKantorski/kmessaging/bridged/internal/upgrade"
)

// Network: one bridgev2 bridge (one network connector) with our Matrix side,
// its own database, store and media under DataDir/<name>
type Network struct {
	Name    string
	Display string
	Conn    bridgev2.NetworkConnector
	// changes to the network's default config, after it is loaded
	Configure func(cfg any)
	// the network's own albums, if it has them
	Together mx.Together

	Bridge *bridgev2.Bridge
	MX     *mx.Connector
	Store  *store.Store
	User   *bridgev2.User
	Log    zerolog.Logger

	// why it did not start: the others work without it. FailedNewer: its
	// database is from a newer version of the bridge's libraries
	Failed      string
	FailedNewer bool

	// closed when the accounts have been told to connect
	connecting chan struct{}

	olderRuns olderRuns

	freshMu sync.Mutex
	// how people are asked about (a test's own; nil: metaPeople)
	freshAsk func(context.Context, *bridgev2.UserLogin, *bridgev2.Portal) error

	presenceOnce sync.Once
	presence     *presenceWatch
}

// Start opens the network's databases and connects its accounts. After an
// error the network is only a name with Failed set.
func (n *Network) Start(ctx context.Context, dataDir string, notifier mx.Notifier, log zerolog.Logger) error {
	err := n.start(ctx, dataDir, notifier, log)
	if err != nil {
		n.Failed = err.Error()
		n.FailedNewer = errors.Is(err, dbutil.ErrUnsupportedDatabaseVersion)
		n.Bridge, n.Store, n.User = nil, nil, nil
	}
	return err
}

func (n *Network) start(ctx context.Context, dataDir string, notifier mx.Notifier, log zerolog.Logger) (err error) {
	dir := filepath.Join(dataDir, n.Name)
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	n.Log = log.With().Str("network", n.Name).Logger()

	// a copy of the databases while newer libraries change them
	guard, err := upgrade.Before(dir, upgrade.Libraries())
	if err != nil {
		return err
	}
	var db *dbutil.Database
	opened := false
	defer func() {
		if err == nil {
			return
		}
		if n.Bridge != nil && opened {
			n.Bridge.StopWithTimeout(5 * time.Second)
		}
		if n.Store != nil {
			_ = n.Store.Close()
		}
		if db != nil {
			_ = db.Close()
		}
		if !opened {
			if undoErr := guard.Failed(); undoErr != nil {
				n.Log.Err(undoErr).Msg("could not put the databases back")
			}
		}
	}()
	if n.Store, err = store.Open(filepath.Join(dir, "store.db")); err != nil {
		return fmt.Errorf("store: %w", err)
	}
	db, err = dbutil.NewFromConfig("kmessaging-bridged/"+n.Name, dbutil.Config{
		PoolConfig: dbutil.PoolConfig{
			Type:         "sqlite3-fk-wal",
			URI:          "file:" + filepath.Join(dir, "bridge.db") + "?_txlock=immediate",
			MaxOpenConns: 5,
			MaxIdleConns: 1,
		},
	}, dbutil.ZeroLogger(n.Log.With().Str("db_section", "main").Logger()))
	if err != nil {
		return fmt.Errorf("database: %w", err)
	}

	// the network's own config: its example, as is
	example, data, _ := n.Conn.GetConfig()
	if data != nil && example != "" {
		if err = yaml.Unmarshal([]byte(example), data); err != nil {
			return fmt.Errorf("network config: %w", err)
		}
		if n.Configure != nil {
			n.Configure(data)
		}
	}

	// files recorded under another folder (the data folder moved): here now
	if moved, err := n.Store.RebaseMedia(ctx, filepath.Join(dir, "media")); err != nil {
		n.Log.Warn().Err(err).Msg("could not repoint moved media")
	} else if moved > 0 {
		n.Log.Info().Int("files", moved).Msg("media repointed to the moved data folder")
	}
	n.MX = &mx.Connector{
		Together: n.Together,
		Network:  n.Name,
		Server:   n.Name + ".kmessaging",
		Store:    n.Store,
		MediaDir: filepath.Join(dir, "media"),
		Notifier: notifier,
		Log:      n.Log.With().Str("component", "matrix").Logger(),
	}
	cfg := &bridgeconfig.BridgeConfig{
		CommandPrefix:                 "!kmb",
		PrivateChatPortalMeta:         true,
		SplitPortals:                  false,
		TransientStateDebounce:        2 * time.Second,
		SendReconnectWait:             10 * time.Second,
		UnknownErrorAutoReconnect:     30 * time.Second,
		UnknownErrorMaxAutoReconnects: 10,
		DeduplicateMatrixMessages:     true,
		BridgeMute:                    true,
		// none: a message is handled before the network hears it has arrived.
		// Queued in memory, those behind a slow download were gone for good
		// when the app was closed, as the network does not send them twice
		PortalEventBuffer: 0,
		CrossRoomReplies:  true,
		Permissions: bridgeconfig.PermissionConfig{
			"@me:" + n.MX.Server: &bridgeconfig.PermissionLevelAdmin,
		},
		Backfill: bridgeconfig.BackfillConfig{
			Enabled:              true,
			MaxInitialMessages:   50,
			MaxCatchupMessages:   500,
			UnreadHoursThreshold: 720,
			Threads:              bridgeconfig.BackfillThreadsConfig{MaxInitialMessages: 50},
			Queue: bridgeconfig.BackfillQueueConfig{
				Enabled: true,
				// by itself only what costs nobody anything: the phone is
				// asked for more only by "older" (older.go)
				Manual:     true,
				BatchSize:  50,
				BatchDelay: 5,
				MaxBatches: 4,
			},
		},
	}
	n.Bridge = bridgev2.NewBridge(networkid.BridgeID(n.Name), db, n.Log, cfg, n.MX, n.Conn, commands.NewProcessor)
	// Bridge.Start in its two parts: the databases are changed in the first,
	// and once the accounts connect no copy of them may come back
	bctx := n.Log.WithContext(ctx)
	if err = n.Bridge.StartConnectors(bctx); err != nil {
		return fmt.Errorf("bridge: %w", err)
	}
	if err = guard.Done(); err != nil {
		return fmt.Errorf("database: %w", err)
	}
	opened = true
	if stuck, err := n.Store.FailInterrupted(ctx, "Interrupted before it was sent"); err != nil {
		n.Log.Warn().Err(err).Msg("could not mark interrupted messages")
	} else if stuck > 0 {
		n.Log.Info().Int64("messages", stuck).Msg("were being sent when the daemon stopped")
	}
	if marked, err := n.MX.MarkAlbums(ctx); err != nil {
		n.Log.Warn().Err(err).Msg("could not mark the stored albums")
	} else if marked > 0 {
		n.Log.Info().Int("messages", marked).Msg("stored messages noted as parts of albums")
	}
	if err := n.readBlocked(ctx); err != nil {
		n.Log.Warn().Err(err).Msg("could not read who is blocked")
	}
	users, err := n.Bridge.GetUsersToStart(bctx)
	if err != nil {
		return fmt.Errorf("bridge: %w", err)
	}
	if n.User, err = n.Bridge.GetUserByMXID(ctx, n.MX.MeMXID()); err != nil {
		return fmt.Errorf("local user: %w", err)
	}
	// Bridge.StartLogins, not waited for: connecting takes seconds (Messenger
	// asks for its page first), and the stored chats can be read meanwhile
	n.connecting = make(chan struct{})
	go func() {
		defer close(n.connecting)
		n.Bridge.StartLoginsForUsers(bctx, users)
		n.Bridge.PostStart(bctx)
	}()
	return nil
}

// Stop: the context given to Start is to be cancelled before
func (n *Network) Stop() {
	if n.connecting != nil {
		// (it starts the backfill queue, which must not come after the stop)
		select {
		case <-n.connecting:
		case <-time.After(5 * time.Second):
			n.Log.Warn().Msg("still connecting, stopped anyway")
		}
	}
	if n.Bridge != nil {
		n.Bridge.StopWithTimeout(5 * time.Second)
	}
	if n.Store != nil {
		_ = n.Store.Close()
	}
}

func init() {
	// (in half minutes) a message that takes longer, a download that hangs,
	// goes on by itself and lets the ones behind it through
	bridgev2.EventHandlingTimeoutTicks = 2
}

type LoginInfo struct {
	ID      string `json:"id"`
	Name    string `json:"name"`
	State   string `json:"state"`
	Error   string `json:"error,omitempty"`
	Message string `json:"message,omitempty"`
	// the account's own profile on the network, for the user's picture
	// beside their messages
	ProfileName string `json:"profile_name,omitempty"`
	AvatarPath  string `json:"avatar_path,omitempty"`
}

func (n *Network) Logins() []LoginInfo {
	states := n.MX.LoginStates()
	var out []LoginInfo
	for _, l := range n.User.GetUserLogins() {
		li := LoginInfo{ID: string(l.ID), Name: l.RemoteName}
		li.ProfileName, li.AvatarPath = n.selfProfile(l)
		if st, ok := states[l.ID]; ok {
			li.State, li.Error, li.Message = string(st.StateEvent), string(st.Error), st.Message
		}
		out = append(out, li)
	}
	return out
}

// selfProfile: the login's name and picture. The connector puts them in
// RemoteProfile; Meta's takes the avatar from the user's own ghost when it
// connects, before that ghost may have one, so the ghost fills in the rest
// (Meta's login ids are the user's own network ids).
func (n *Network) selfProfile(l *bridgev2.UserLogin) (name, avatarPath string) {
	ctx := context.Background()
	name, avatar := l.RemoteProfile.Name, string(l.RemoteProfile.Avatar)
	if name == "" || avatar == "" {
		if g, _ := n.Bridge.GetExistingGhostByID(ctx, networkid.UserID(l.ID)); g != nil {
			if name == "" {
				name = g.Name
			}
			if avatar == "" {
				avatar = string(g.AvatarMXC)
			}
		}
	}
	return name, n.MX.LocalPath(ctx, avatar)
}
