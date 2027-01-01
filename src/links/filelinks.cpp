#include "filelinks.h"

#include "sealed.h"
#include "../service.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QNetworkReply>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUuid>

#include <openssl/evp.h>

#include <algorithm>

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcLinks, "kmessaging.links")

namespace {

// (for testing: a server of one's own, on this computer only)
QString testServer()
{
    static const QString at = [] {
        const QString s = qEnvironmentVariable("KMESSAGING_GOFILE_TEST");
        return s.startsWith("http://127.0.0.1:"_L1) ? s : QString();
    }();
    return at;
}
QUrl uploadUrl() { return QUrl((testServer().isEmpty() ? u"https://upload.gofile.io"_s : testServer()) + u"/uploadfile"_s); }
QUrl contentsUrl() { return QUrl((testServer().isEmpty() ? u"https://api.gofile.io"_s : testServer()) + u"/contents"_s); }

QString lockedFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/tolink"_s;
}

QString listFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/filelinks-" KMESSAGING_EXE ".json"_s;
}

// a name inside a header's quotes, as browsers write it
QByteArray quoted(QString name)
{
    name.replace(u'"', u"%22"_s).replace(u'\r', u"%0D"_s).replace(u'\n', u"%0A"_s);
    return '"' + name.toUtf8() + '"';
}

// SHA-256 of what is in the files, whatever their names and order; empty when
// one can't be read, or it was stopped
QString sumOf(const QStringList &files, const std::atomic_bool &stop, const std::function<void(double)> &progress)
{
    qint64 all = 0, done = 0;
    for (const QString &f : files)
        all += QFileInfo(f).size();
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> md(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    const auto hash = [&md](const std::function<bool(const std::function<void(const QByteArray &)> &)> &feed) -> QByteArray {
        QByteArray out(32, 0);
        unsigned n = 0;
        if (!md || EVP_DigestInit_ex(md.get(), EVP_sha256(), nullptr) != 1
            || !feed([&md](const QByteArray &b) { EVP_DigestUpdate(md.get(), b.constData(), size_t(b.size())); })
            || EVP_DigestFinal_ex(md.get(), reinterpret_cast<unsigned char *>(out.data()), &n) != 1)
            return {};
        return out;
    };
    QByteArrayList sums;
    for (const QString &path : files) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        const QByteArray sum = hash([&](const auto &take) {
            while (!f.atEnd()) {
                const QByteArray piece = f.read(1 << 20);
                if (stop || piece.isEmpty())
                    return false;
                take(piece);
                done += piece.size();
                progress(double(done) / double(std::max<qint64>(1, all)));
            }
            return true;
        });
        if (sum.isEmpty())
            return {};
        sums << sum;
    }
    if (sums.size() == 1)
        return QString::fromLatin1(sums.first().toHex());
    std::sort(sums.begin(), sums.end());
    return QString::fromLatin1(hash([&](const auto &take) { take(sums.join()); return true; }).toHex());
}

// no more files than this are asked about, of one link
constexpr qsizetype kAskedAbout = 20;

} // namespace

FileLinks::FileLinks(QObject *parent)
    : QObject(parent)
{
    // left behind by a crash: nothing waits for them any more
    QDir(lockedFolder()).removeRecursively();
    load();
}

FileLinks::~FileLinks()
{
    if (m_cancel)
        *m_cancel = true;
}

QVariantList FileLinks::sent() const
{
    QVariantList out;
    for (const Sent &s : m_sent)
        out << QVariantMap{{u"id"_s, s.id}, {u"name"_s, s.name}, {u"link"_s, s.link}, {u"password"_s, s.password}, {u"ms"_s, s.ms}};
    return out;
}

QString FileLinks::newPassword() const { return sealed::newPassword(); }

QString FileLinks::message(const QString &text, const QString &name, qint64 size, const QString &link, const QString &password)
{
    QString m = text.trimmed();
    if (!m.isEmpty())
        m += u"\n\n"_s;
    m += u"📎 "_s + name + u" ("_s + QLocale().formattedDataSize(size, 1, QLocale::DataSizeTraditionalFormat) + u")\n"_s + link;
    if (!password.isEmpty())
        m += u'\n' + tr("Password: %1").arg(password);
    return m;
}

void FileLinks::send(const QString &chatId, const QStringList &paths, const QString &text, const QString &replyTo, int lock,
                     const QString &password, int level, const QVariantMap &options)
{
    if (chatId.isEmpty() || paths.isEmpty())
        return;
    Job job;
    job.chatId = chatId;
    job.files = paths;
    job.text = text;
    job.replyTo = replyTo;
    job.lock = lock;
    job.password = lock == Open ? QString() : password;
    job.level = std::clamp(level, 0, 3);
    job.tellPassword = options.value(u"tellPassword"_s, true).toBool();
    job.ownPassword = options.value(u"ownPassword"_s).toBool();
    job.reuse = options.value(u"reuse"_s, true).toBool();
    job.name = paths.size() == 1 ? QFileInfo(paths.first()).fileName() : tr("%n file(s)", "", int(paths.size()));
    for (const QString &p : paths)
        job.size += QFileInfo(p).size();
    m_queue << job;
    next();
}

void FileLinks::cancel(const QString &chatId)
{
    m_queue.removeIf([&](const Job &j) { return j.chatId == chatId; });
    if (!m_job || m_job->chatId != chatId)
        return;
    if (m_cancel)
        *m_cancel = true; // (its worker says when it has stopped)
    else if (m_reply) {
        m_job->cancelled = true;
        m_reply->abort();
    }
}

void FileLinks::next()
{
    if (m_job || m_queue.isEmpty())
        return;
    m_job = std::make_unique<Job>(m_queue.takeFirst());
    check();
}

// what is in the files: to know them again, now or the next time
void FileLinks::check()
{
    show(u"check"_s, 0);
    m_cancel = std::make_shared<std::atomic_bool>(false);
    QThreadPool::globalInstance()->start([self = QPointer<FileLinks>(this), stop = m_cancel, files = m_job->files] {
        int told = 0;
        const QString sum = sumOf(files, *stop, [&](double f) {
            if (int(f * 100) == told)
                return;
            told = int(f * 100);
            QMetaObject::invokeMethod(qApp, [self, stop, f] {
                if (self && self->m_cancel == stop && !*stop)
                    self->show(u"check"_s, f);
            });
        });
        QMetaObject::invokeMethod(qApp, [self, stop, sum] {
            if (!self || self->m_cancel != stop)
                return;
            self->m_cancel.reset();
            if (*stop) {
                self->end(u"cancelled"_s);
                return;
            }
            // (one that can't be read is told of by what reads it next)
            self->m_job->sum = sum;
            self->lookBack();
        });
    });
}

// the same files sent before, locked the same way: their link will do. With a
// password of the user's own only when it was that one; one made here gives way
// to theirs
void FileLinks::lookBack()
{
    if (m_job->reuse && !m_job->sum.isEmpty()) {
        for (const Sent &s : std::as_const(m_sent)) {
            if (s.sum != m_job->sum || s.lock != m_job->lock || s.files.isEmpty()
                || (m_job->lock != Open && m_job->ownPassword && s.password != m_job->password))
                continue;
            QStringList ask = s.files;
            while (ask.size() > kAskedAbout) // (some of many)
                ask.removeAt(ask.size() / 2);
            stillThere(s.id, ask);
            return;
        }
    }
    prepare();
}

// Gofile tells only the owner whether a file is there: by setting its date
void FileLinks::stillThere(const QString &id, QStringList files)
{
    const auto at = std::find_if(m_sent.cbegin(), m_sent.cend(), [&](const Sent &s) { return s.id == id; });
    if (at == m_sent.cend()) {
        prepare();
        return;
    }
    if (files.isEmpty()) {
        Sent s = *at;
        s.ms = QDateTime::currentMSecsSinceEpoch();
        m_sent.removeIf([&](const Sent &x) { return x.id == id; });
        m_sent.prepend(s);
        save();
        Q_EMIT sentChanged();
        m_job->link = s.link;
        m_job->password = s.password;
        m_job->name = s.name;
        say(s.shown, s.size);
        Q_EMIT reused(s.name);
        end();
        return;
    }
    show(u"check"_s, 1);
    QNetworkRequest request(QUrl(contentsUrl().toString() + u'/' + files.takeFirst() + u"/update"_s));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Bearer " + at->token.toUtf8());
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_net.sendCustomRequest(request, "PUT",
        QJsonDocument(QJsonObject{{"attribute"_L1, "modTime"_L1}, {"attributeValue"_L1, double(QDateTime::currentSecsSinceEpoch())}}).toJson(QJsonDocument::Compact));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, files] {
        reply->deleteLater();
        if (m_reply != reply || !m_job)
            return;
        m_reply = nullptr;
        if (m_job->cancelled) {
            end(u"cancelled"_s);
            return;
        }
        const QString status = QJsonDocument::fromJson(reply->readAll()).object().value("status"_L1).toString();
        if (status == "ok"_L1) {
            stillThere(id, files);
            return;
        }
        qCInfo(lcLinks) << "sent before, not there now:" << reply->error() << status;
        if (status == "error-notFound"_L1) {
            forget(id); // its link leads nowhere
            lookBack();
        } else {
            prepare();
        }
    });
}

void FileLinks::prepare()
{
    if (m_job->lock == Open && (m_job->level == 0 || !sealed::worthPacking(m_job->files))) {
        m_job->upload = m_job->files;
        uploadNext();
    } else {
        lockUp();
    }
}

void FileLinks::show(const QString &stage, double fraction)
{
    m_sending.insert(m_job->chatId, QVariantMap{{u"name"_s, m_job->name}, {u"fraction"_s, fraction}, {u"index"_s, m_job->at},
                                                {u"count"_s, std::max<qsizetype>(1, m_job->upload.size())}, {u"stage"_s, stage}});
    Q_EMIT sendingChanged();
}

void FileLinks::lockUp()
{
    const QString stage = m_job->lock == Open ? u"pack"_s : u"lock"_s;
    show(stage, 0);
    QDir().mkpath(lockedFolder());
    // (a locked one's name says nothing of what is in it: Gofile shows it)
    const QString some = QUuid::createUuid().toString(QUuid::Id128).left(8);
    QString to = lockedFolder() + u"/files-"_s + some + (m_job->lock == SevenZip ? u".7z"_s : u".zip"_s);
    if (m_job->lock == Open && m_job->files.size() == 1) {
        QDir().mkpath(lockedFolder() + u'/' + some);
        to = lockedFolder() + u'/' + some + u'/' + QFileInfo(m_job->files.first()).fileName() + u".zip"_s;
    }
    m_cancel = std::make_shared<std::atomic_bool>(false);
    QThreadPool::globalInstance()->start([self = QPointer<FileLinks>(this), stop = m_cancel, to, files = m_job->files,
                                          password = m_job->password, kind = sealed::Kind(m_job->lock),
                                          level = sealed::Level(m_job->level), stage] {
        QString error;
        int told = -1;
        const auto progress = [&](double f) {
            if (int(f * 100) == told)
                return;
            told = int(f * 100);
            QMetaObject::invokeMethod(qApp, [self, stop, f, stage] {
                if (self && self->m_cancel == stop && !*stop)
                    self->show(stage, f);
            });
        };
        const bool ok = sealed::write(kind, files, to, password, level, *stop, progress, &error);
        QMetaObject::invokeMethod(qApp, [self, stop, ok, to, error] {
            if (!self || self->m_cancel != stop) {
                QFile::remove(to);
                return;
            }
            self->m_cancel.reset();
            self->m_job->archive = to;
            if (*stop)
                self->end(u"cancelled"_s);
            else if (!ok)
                self->end((self->m_job->lock == Open ? tr("Could not pack the files: %1") : tr("Could not lock the files: %1")).arg(error));
            else {
                self->m_job->upload = {to};
                self->uploadNext();
            }
        });
    });
}

void FileLinks::uploadNext()
{
    const QString path = m_job->upload.at(m_job->at);
    auto *file = new QFile(path);
    if (!file->open(QIODevice::ReadOnly)) {
        const QString why = file->errorString();
        delete file;
        end(tr("Could not read %1: %2").arg(QFileInfo(path).fileName(), why));
        return;
    }
    show(u"upload"_s, 0);
    auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    // the first makes the account and the folder, the rest join it there
    if (!m_job->folder.isEmpty()) {
        QHttpPart folder;
        folder.setRawHeader("Content-Disposition", "form-data; name=\"folderId\"");
        folder.setBody(m_job->folder.toUtf8());
        form->append(folder);
    }
    QHttpPart part;
    part.setRawHeader("Content-Type", QMimeDatabase().mimeTypeForFile(path).name().toLatin1());
    part.setRawHeader("Content-Disposition", "form-data; name=\"file\"; filename=" + quoted(QFileInfo(path).fileName()));
    part.setBodyDevice(file);
    file->setParent(form);
    form->append(part);

    QNetworkRequest request(uploadUrl());
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false); // one large body: nothing to gain
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    if (!m_job->token.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + m_job->token.toUtf8());
    QNetworkReply *reply = m_net.post(request, form);
    form->setParent(reply);
    m_reply = reply;
    connect(reply, &QNetworkReply::uploadProgress, this, [this, reply, told = -1](qint64 done, qint64 all) mutable {
        if (reply != m_reply || all <= 0 || int(done * 100 / all) == told)
            return;
        told = int(done * 100 / all);
        show(u"upload"_s, double(done) / double(all));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { uploaded(reply); });
}

void FileLinks::uploaded(QNetworkReply *reply)
{
    reply->deleteLater();
    m_reply = nullptr;
    if (reply->error() == QNetworkReply::OperationCanceledError) {
        end(u"cancelled"_s);
        return;
    }
    const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
    const QString status = answer.value("status"_L1).toString();
    const QJsonObject data = answer.value("data"_L1).toObject();
    const QUrl link(data.value("downloadPage"_L1).toString());
    if (status != "ok"_L1 || link.scheme() != "https"_L1 || (link.host() != "gofile.io"_L1 && !link.host().endsWith(".gofile.io"_L1))) {
        qCWarning(lcLinks) << "upload:" << reply->error() << status;
        end(status == "error-rateLimit"_L1 ? tr("Gofile takes no more from this address for now. Try again later.")
            : status == "error-limits"_L1  ? tr("Gofile's limit for guests is used up.")
            : !status.isEmpty()            ? tr("Gofile did not take the file (%1).").arg(status)
                                           : tr("Could not reach Gofile: %1").arg(reply->errorString()));
        return;
    }
    if (m_job->folder.isEmpty()) {
        m_job->folder = data.value("parentFolder"_L1).toString();
        m_job->token = data.value("guestToken"_L1).toString();
        m_job->link = link.toString();
    }
    if (const QString id = data.value("id"_L1).toString(); !id.isEmpty())
        m_job->ids << id;
    // (without a folder to join, each more would be a link of its own)
    if (++m_job->at < m_job->upload.size()) {
        if (m_job->folder.isEmpty() || m_job->token.isEmpty())
            end(tr("Gofile's answer was not understood."));
        else
            uploadNext();
        return;
    }
    finish();
}

void FileLinks::finish()
{
    // an archive by its own name and size: that is what will be downloaded
    const bool archive = !m_job->archive.isEmpty();
    const QString shown = archive ? QFileInfo(m_job->archive).fileName() : m_job->name;
    const qint64 size = archive ? QFileInfo(m_job->archive).size() : m_job->size;
    // the key to delete them first: the message may still fail
    if (!m_job->folder.isEmpty() && !m_job->token.isEmpty()) {
        m_sent.prepend({m_job->folder, m_job->token, m_job->link, m_job->name, m_job->password, QDateTime::currentMSecsSinceEpoch(),
                        // (all of them, or not to be known again)
                        m_job->sum, m_job->ids.size() == m_job->upload.size() ? m_job->ids : QStringList(), m_job->lock, shown, size});
        save();
        Q_EMIT sentChanged();
    }
    say(shown, size);
    m_job->folder.clear(); // it stays there
    end();
}

// the message with the link, and the password where it belongs. (shown: the
// archive's name, which tells nothing when the password is kept out)
void FileLinks::say(const QString &shown, qint64 size)
{
    const bool locked = !m_job->password.isEmpty();
    const QString body = message(m_job->text, locked && m_job->tellPassword ? m_job->name : shown, size, m_job->link,
                                 m_job->tellPassword ? m_job->password : QString());
    if (Service *service = Service::byName(Service::nameForId(m_job->chatId)))
        service->call(u"send_text"_s,
                      {{u"chat_id"_s, m_job->chatId}, {u"text"_s, body}, {u"reply_to"_s, m_job->replyTo}, {u"key"_s, Messenger::makeKey()}},
                      [self = QPointer<FileLinks>(this), chat = m_job->chatId](const QVariantMap &, const QVariantMap &error) {
                          if (self && !error.isEmpty())
                              Q_EMIT self->failed(chat, error.value(u"message"_s).toString());
                      });
    if (locked && !m_job->tellPassword)
        Q_EMIT passwordToTell(m_job->name, m_job->password);
}

// the job is over: sent, or with why not
void FileLinks::end(const QString &error)
{
    const std::unique_ptr<Job> job = std::move(m_job);
    if (!job->archive.isEmpty()) {
        QFile::remove(job->archive);
        if (const QString own = QFileInfo(job->archive).path(); own != lockedFolder())
            QDir().rmdir(own);
    }
    // some of its files are there, and no link will lead to them
    if (!job->folder.isEmpty() && !job->token.isEmpty())
        erase(job->folder, job->token, {});
    m_sending.remove(job->chatId);
    Q_EMIT sendingChanged();
    if (!error.isEmpty() && error != "cancelled"_L1)
        Q_EMIT failed(job->chatId, error);
    next();
}

void FileLinks::erase(const QString &folder, const QString &token, const std::function<void(bool, const QString &)> &done)
{
    QNetworkRequest request(contentsUrl());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    request.setTransferTimeout(30000);
    QNetworkReply *reply = m_net.sendCustomRequest(request, "DELETE", QJsonDocument(QJsonObject{{"contentsId"_L1, folder}}).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const QString status = QJsonDocument::fromJson(reply->readAll()).object().value("status"_L1).toString();
        // (gone already is as good)
        const bool ok = status == "ok"_L1 || status == "error-notFound"_L1;
        if (!ok)
            qCWarning(lcLinks) << "delete:" << reply->error() << status;
        if (done)
            done(ok, status.isEmpty() ? reply->errorString() : status);
    });
}

void FileLinks::remove(const QString &id)
{
    for (const Sent &s : std::as_const(m_sent))
        if (s.id == id) {
            erase(s.id, s.token, [this, id](bool ok, const QString &error) {
                if (ok)
                    forget(id);
                else
                    Q_EMIT failed({}, tr("Could not delete the file from Gofile: %1").arg(error));
            });
            return;
        }
}

void FileLinks::forget(const QString &id)
{
    if (m_sent.removeIf([&](const Sent &s) { return s.id == id; }) == 0)
        return;
    save();
    Q_EMIT sentChanged();
}

void FileLinks::load()
{
    QFile f(listFile());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        m_sent << Sent{o.value("id"_L1).toString(),   o.value("token"_L1).toString(),    o.value("link"_L1).toString(),
                       o.value("name"_L1).toString(), o.value("password"_L1).toString(), qint64(o.value("ms"_L1).toDouble()),
                       o.value("sum"_L1).toString(), o.value("files"_L1).toString().split(u',', Qt::SkipEmptyParts), o.value("lock"_L1).toInt(),
                       o.value("shown"_L1).toString(), qint64(o.value("size"_L1).toDouble())};
    }
}

void FileLinks::save() const
{
    QJsonArray list;
    for (const Sent &s : m_sent)
        list << QJsonObject{{"id"_L1, s.id}, {"token"_L1, s.token}, {"link"_L1, s.link}, {"name"_L1, s.name}, {"password"_L1, s.password}, {"ms"_L1, double(s.ms)},
                            {"sum"_L1, s.sum}, {"files"_L1, s.files.join(u',')}, {"lock"_L1, s.lock}, {"shown"_L1, s.shown}, {"size"_L1, double(s.size)}};
    QDir().mkpath(QFileInfo(listFile()).path());
    QSaveFile f(listFile());
    if (!f.open(QIODevice::WriteOnly))
        return;
    // tokens and passwords: nobody else's to read
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
    f.commit();
}
