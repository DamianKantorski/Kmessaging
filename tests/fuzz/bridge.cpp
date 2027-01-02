// The bridge's JSON as the app reads it (events, pages, chats), and rows of
// Protobuf on their way to QML and back.
#include "pbconvert.h"
#include "rig.h"

#include "whatevr/v2/messages.pb.h"

#include <QGuiApplication>

#include <absl/log/globals.h>

namespace
{
int argc = 1;
char name[] = "fuzz";
char *argv[] = {name, nullptr};

void quiet(QtMsgType, const QMessageLogContext &, const QString &) {}

Rig *rig()
{
    static Rig *r = [] {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QGuiApplication(argc, argv);
        qInstallMessageHandler(quiet);
        absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfinity);
        auto *one = new Rig;
        one->strict = true;
        one->up();
        (void)one->messages(u"r1"_s, 10);
        one->reply(one->asked(u"history"_s), Rig::page({message(u"m1"_s, 1000)}, false));
        (void)one->view(u"chats"_s);
        return one;
    }();
    return r;
}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return 0;
    Rig *r = rig();
    const QByteArray raw(reinterpret_cast<const char *>(data) + 1, qsizetype(size) - 1);
    static const char *const kinds[] = {"event", "room", "typing", "receipt", "login", "event_removed"};
    switch (const int what = data[0] % 9; what) {
    case 0: case 1: case 2: case 3: case 4: case 5: {
        QJsonObject o = QJsonDocument::fromJson(raw).object();
        o["room"_L1] = u"r1"_s;
        r->update(QString::fromLatin1(kinds[what]), o);
        break;
    }
    case 6: // a whole message, its fields any
    {
        QJsonObject m = message(u"m2"_s, 2000);
        const QJsonObject o = QJsonDocument::fromJson(raw).object();
        for (auto it = o.begin(); it != o.end(); ++it)
            m.insert(it.key(), it.value());
        r->update(u"event"_s, {{"event"_L1, m}, {"room"_L1, u"r1"_s}});
        r->update(u"event_removed"_s, {{"room"_L1, u"r1"_s}, {"event"_L1, m["id"_L1]}});
        break;
    }
    case 7: // anything at all
        r->sayRaw(raw);
        break;
    case 8: {
        whatevr::v2::MessageRow row;
        if (!row.ParseFromString(raw.toStdString()))
            break;
        whatevr::v2::MessageRow again;
        QString error;
        (void)pb::fromVariant(pb::toVariant(row), &again, &error);
        break;
    }
    }
    return 0;
}
