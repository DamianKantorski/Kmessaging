//go:build signal

package album

import (
	"context"
	"errors"
	"fmt"
	"slices"
	"time"

	"go.mau.fi/mautrix-signal/pkg/connector"
	"go.mau.fi/mautrix-signal/pkg/libsignalgo"
	"go.mau.fi/mautrix-signal/pkg/msgconv"
	"go.mau.fi/mautrix-signal/pkg/signalid"
	"go.mau.fi/mautrix-signal/pkg/signalmeow"
	"go.mau.fi/mautrix-signal/pkg/signalmeow/protobuf/signalpb"
	"go.mau.fi/mautrix-signal/pkg/signalmeow/types"
	"maunium.net/go/mautrix/bridgev2"
	"maunium.net/go/mautrix/bridgev2/database"
	"maunium.net/go/mautrix/event"

	"github.com/DamianKantorski/kmessaging/bridged/internal/mx"
)

// Signal: one message with several attachments.
func Signal(ctx context.Context, login *bridgev2.UserLogin, portal *bridgev2.Portal, items []*mx.AlbumItem, replyTo *database.Message) bool {
	s, ok := login.Client.(*connector.SignalClient)
	if !ok || s.Client == nil || !s.IsLoggedIn() || len(items) < 2 {
		return false
	}
	for _, it := range items {
		if it.Content.MsgType != event.MsgImage && it.Content.MsgType != event.MsgVideo {
			return false
		}
	}
	user, group, err := signalid.ParsePortalID(portal.ID)
	if err != nil || !mayWrite(ctx, s, portal, group) {
		return false // (one by one: the connector says why not)
	}

	// the files first: until the message itself leaves, each can be taken out
	var msg *signalpb.DataMessage
	var going []*mx.AlbumItem
	for _, it := range items {
		content := *it.Content
		one, err := s.Main.MsgConv.ToSignal(ctx, s.Client, portal, it.Event, &content, false, replyTo)
		if !it.Begin() {
			continue
		}
		if err != nil {
			it.Failed(fmt.Errorf("failed to upload: %w", err))
			continue
		}
		msg = joined(msg, one)
		going = append(going, it)
	}
	if len(going) == 0 {
		return true
	}

	// (its time is the message's name on Signal)
	ts := uint64(going[0].Event.Timestamp)
	msg.Timestamp = &ts
	if err = sendSignal(ctx, s, user, group, signalmeow.WrapDataMessage(msg)); err != nil {
		for _, it := range going {
			it.Failed(err)
		}
		return true
	}
	for i, it := range going {
		it.Sent(&database.Message{
			ID:        signalid.MakeMessageID(s.Client.Store.ACI, ts),
			PartID:    signalid.MakeMessagePartID(i),
			SenderID:  signalid.MakeUserID(s.Client.Store.ACI),
			Timestamp: time.UnixMilli(int64(ts)),
			Metadata:  &signalid.MessageMetadata{ContainsAttachments: true},
		})
	}
	return true
}

// joined: the message so far with another's attachment; the text, the reply
// and the timer are the first one's that has them
func joined(all, one *signalpb.DataMessage) *signalpb.DataMessage {
	if all == nil {
		all = one
	} else {
		all.Attachments = append(all.Attachments, one.Attachments...)
		if all.Body == nil {
			all.Body, all.BodyRanges = one.Body, one.BodyRanges
		}
	}
	// a long text goes as a file too: after the pictures, whose places in
	// the message are their names here
	slices.SortStableFunc(all.Attachments, func(a, b *signalpb.AttachmentPointer) int {
		return longText(a) - longText(b)
	})
	return all
}

func longText(a *signalpb.AttachmentPointer) int {
	if a.GetContentType() == msgconv.LongTextContentType {
		return 1
	}
	return 0
}

// mayWrite: not in a group where only its admins do
func mayWrite(ctx context.Context, s *connector.SignalClient, portal *bridgev2.Portal, id types.GroupIdentifier) bool {
	if id == "" {
		return true
	}
	meta, ok := portal.Metadata.(*signalid.PortalMetadata)
	if !ok {
		return false
	}
	group, _, err := s.Client.RetrieveGroupByID(ctx, id, meta.Revision)
	if err != nil || !group.AnnouncementsOnly {
		return err == nil
	}
	for _, m := range group.Members {
		if m.ACI == s.Client.Store.ACI {
			return m.Role == signalmeow.GroupMember_ADMINISTRATOR
		}
	}
	return false
}

func sendSignal(ctx context.Context, s *connector.SignalClient, user libsignalgo.ServiceID, group types.GroupIdentifier, content *signalpb.Content) error {
	if group == "" {
		res := s.Client.SendMessage(ctx, user, content)
		if res.WasSuccessful {
			return nil
		} else if res.Error != nil {
			return res.Error
		}
		return errors.New("Signal did not take the message")
	}
	res, err := s.Client.SendGroupMessage(ctx, group, content)
	if err != nil {
		return err
	}
	// (to nobody and with no failure: a group of one's own)
	if len(res.SuccessfullySentTo) == 0 && len(res.FailedToSendTo) > 0 {
		return fmt.Errorf("failed to send to any members of the group: %w", res.FailureError())
	}
	return nil
}
