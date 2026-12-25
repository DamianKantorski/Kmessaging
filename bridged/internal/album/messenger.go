package album

import (
	"context"
	"errors"
	"fmt"
	"strconv"
	"time"

	"go.mau.fi/mautrix-meta/pkg/connector"
	"go.mau.fi/mautrix-meta/pkg/messagix/methods"
	"go.mau.fi/mautrix-meta/pkg/messagix/socket"
	"go.mau.fi/mautrix-meta/pkg/messagix/table"
	"go.mau.fi/mautrix-meta/pkg/metaid"
	"go.mau.fi/mautrix-meta/pkg/msgconv/mediadl"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/bridgev2/networkid"
	"maunium.net/go/mautrix/event"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

// Messenger: one message with several attachments, in the chats that are not
// end-to-end encrypted; in those that are, a photo is a message.
func Messenger(ctx context.Context, login *bridgev2.UserLogin, portal *bridgev2.Portal, items []*mx.AlbumItem, replyTo *database.Message) bool {
	m, ok := login.Client.(*connector.MetaClient)
	if !ok || m.Client == nil || len(items) < 2 {
		return false
	}
	meta, ok := portal.Metadata.(*metaid.PortalMetadata)
	if !ok || !oneMessage(meta.ThreadType) {
		return false
	}
	for _, it := range items {
		if it.Content.MsgType != event.MsgImage && it.Content.MsgType != event.MsgVideo {
			return false
		}
	}

	// the files first: until the message itself leaves, each can be taken out
	var ids []int64
	var going []*mx.AlbumItem
	for i, it := range items {
		content := *it.Content
		id, err := mediadl.ReuploadFileToMeta(ctx, m.Client.GetHTTP(), m.Client.MessengerLite.GetNativeSession(), portal, &content)
		if err != nil && i == 0 {
			return false // (a session to renew: the connector knows how)
		}
		if !it.Begin() {
			continue
		}
		if err != nil {
			it.Failed(fmt.Errorf("failed to upload: %w", err))
			continue
		}
		ids = append(ids, id)
		going = append(going, it)
	}
	if len(going) == 0 {
		return true
	}

	otid := methods.GenerateEpochID()
	task := &socket.SendMessageTask{
		ThreadId:         metaid.ParseFBPortalID(portal.ID),
		Otid:             otid,
		Source:           table.MESSENGER_INBOX_IN_THREAD,
		InitiatingSource: table.FACEBOOK_INBOX,
		SendType:         table.MEDIA,
		SyncGroup:        1,
		AttachmentFBIds:  ids,
	}
	if portal.MessageRequest {
		task.Source = table.MESSENGER_INBOX_PENDING_REQUESTS
	}
	if c := items[0].Content; c.FileName != "" && c.Body != c.FileName {
		task.Text = c.Body
	}
	if replyTo != nil {
		if to, ok := metaid.ParseMessageID(replyTo.ID).(metaid.ParsedFBMessageID); ok {
			task.ReplyMetaData = &socket.ReplyMetaData{ReplyMessageId: to.ID, ReplySourceType: 1,
				ReplySender: metaid.ParseUserID(replyTo.SenderID)}
		}
	}
	msgID, err := sendMessenger(ctx, m, task, otid)
	if err != nil {
		for _, it := range going {
			it.Failed(err)
		}
		return true
	}

	// Messenger tells of the message on its socket too. If that came first,
	// it is in the chat already, and these are its doubles
	id := metaid.MakeFBMessageID(msgID)
	if parts, _ := portal.Bridge.DB.Message.GetAllPartsByID(ctx, portal.Receiver, id); len(parts) > 0 {
		for _, it := range going {
			it.Gone()
		}
		return true
	}
	ts, _ := methods.ParseMessageID(msgID)
	for i, it := range going {
		row := &database.Message{
			ID:       id,
			PartID:   metaid.MakeMessagePartID(i),
			SenderID: networkid.UserID(login.ID),
			Metadata: &metaid.MessageMetadata{},
		}
		if t := time.UnixMilli(ts); ts > 0 && time.Since(t).Abs() < time.Hour {
			row.Timestamp = t
		}
		it.Sent(row)
	}
	return true
}

// oneMessage: the chats where a message can hold several files
func oneMessage(t table.ThreadType) bool {
	switch t {
	case table.ENCRYPTED_OVER_WA_ONE_TO_ONE, table.ENCRYPTED_OVER_WA_GROUP, table.COMMUNITY_GROUP:
		return false
	}
	return true
}

func sendMessenger(ctx context.Context, m *connector.MetaClient, task *socket.SendMessageTask, otid int64) (string, error) {
	if err := m.Client.WaitUntilCanSendMessages(ctx, 15*time.Second); err != nil {
		return "", err
	}
	// once only: tried again after an error it could arrive twice
	resp, err := m.Client.ExecuteTasks(ctx, task)
	if err != nil {
		return "", err
	} else if resp == nil {
		return "", errors.New("no answer from Messenger")
	}
	for _, r := range resp.LSReplaceOptimsiticMessage {
		if r.OfflineThreadingId == strconv.FormatInt(otid, 10) {
			return r.MessageId, nil
		}
	}
	for _, f := range resp.LSMarkOptimisticMessageFailed {
		return "", fmt.Errorf("Messenger refused the message: %s", f.Message)
	}
	for _, f := range resp.LSHandleFailedTask {
		return "", fmt.Errorf("Messenger did not confirm the message: %s", f.Message)
	}
	return "", errors.New("Messenger did not confirm the message")
}
