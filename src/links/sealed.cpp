#include "sealed.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSet>
#include <QTimeZone>
#include <QtEndian>

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>

#include <memory>

using namespace Qt::StringLiterals;

namespace {

constexpr qsizetype kChunk = 1 << 20;

struct CipherDeleter {
    void operator()(EVP_CIPHER_CTX *c) const { EVP_CIPHER_CTX_free(c); }
};
struct DigestDeleter {
    void operator()(EVP_MD_CTX *c) const { EVP_MD_CTX_free(c); }
};
struct MacDeleter {
    void operator()(EVP_MAC *m) const { EVP_MAC_free(m); }
    void operator()(EVP_MAC_CTX *c) const { EVP_MAC_CTX_free(c); }
};
using Cipher = std::unique_ptr<EVP_CIPHER_CTX, CipherDeleter>;
using Digest = std::unique_ptr<EVP_MD_CTX, DigestDeleter>;

const uchar *bytes(const QByteArray &b) { return reinterpret_cast<const uchar *>(b.constData()); }
uchar *bytes(QByteArray &b) { return reinterpret_cast<uchar *>(b.data()); }

QByteArray randomBytes(int n)
{
    QByteArray b(n, 0);
    return RAND_bytes(bytes(b), n) == 1 ? b : QByteArray();
}

quint32 crc32(quint32 crc, const QByteArray &data)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (const char ch : data)
        crc = table[(crc ^ uchar(ch)) & 0xff] ^ (crc >> 8);
    return ~crc;
}

template<typename T>
void put(QByteArray &out, T v)
{
    const T le = qToLittleEndian(v);
    out.append(reinterpret_cast<const char *>(&le), sizeof le);
}

QString text(const char *s) { return QCoreApplication::translate("FileLinks", s); }

// what both kinds do alike: the files read, the archive written, and how far
struct Writing {
    QStringList files;
    QStringList names;
    QList<qint64> sizes;
    qint64 total = 0, done = 0;
    QFile out;
    const std::atomic_bool &cancelled;
    const std::function<void(double)> &progress;
    QString error;

    bool fail(const QString &why)
    {
        if (error.isEmpty())
            error = why;
        return false;
    }
    bool put(const QByteArray &data) { return out.write(data) == data.size() || fail(out.errorString()); }

    // a file's contents, piece by piece; it has to be as long as it was
    bool read(int i, const std::function<bool(const QByteArray &)> &take)
    {
        QFile in(files[i]);
        if (!in.open(QIODevice::ReadOnly))
            return fail(in.errorString());
        qint64 left = sizes[i];
        while (left > 0) {
            if (cancelled)
                return fail(u"cancelled"_s);
            const QByteArray piece = in.read(std::min<qint64>(left, kChunk));
            if (piece.isEmpty())
                return fail(text(QT_TRANSLATE_NOOP("FileLinks", "The file changed while it was read")));
            left -= piece.size();
            if (!take(piece))
                return false;
            done += piece.size();
            if (progress)
                progress(double(done) / double(total));
        }
        return true;
    }
};

// ------------------------------------------------------------------- 7z
// https://py7zr.readthedocs.io/en/latest/archive_format.html describes it.
// All files one after another make one stream, encrypted ("7zAES"); the list
// of them is encrypted the same way ("encoded header").

constexpr int kCyclesPower = 19;

// the format's numbers: as many bytes as they need
QByteArray number(quint64 v)
{
    QByteArray tail;
    uchar first = 0, mask = 0x80;
    int i = 0;
    for (; i < 8; ++i) {
        if (v < (quint64(1) << (7 * (i + 1)))) {
            first |= uchar(v >> (8 * i));
            break;
        }
        first |= mask;
        mask >>= 1;
    }
    for (int k = 0; k < i; ++k)
        tail.append(char(v >> (8 * k)));
    return QByteArray(1, char(first)) + tail;
}

QByteArray sevenZipKey(const QString &password, const QByteArray &salt)
{
    QByteArray block = salt;
    for (const QChar c : password)
        put<quint16>(block, c.unicode());
    const qsizetype counterAt = block.size();
    block.append(8, 0);
    Digest d(EVP_MD_CTX_new());
    if (!d || EVP_DigestInit_ex(d.get(), EVP_sha256(), nullptr) != 1)
        return {};
    for (quint64 i = 0; i < (quint64(1) << kCyclesPower); ++i) {
        qToLittleEndian(i, block.data() + counterAt);
        EVP_DigestUpdate(d.get(), block.constData(), size_t(block.size()));
    }
    QByteArray key(32, 0);
    unsigned n = 0;
    EVP_DigestFinal_ex(d.get(), bytes(key), &n);
    OPENSSL_cleanse(block.data(), size_t(block.size()));
    return key;
}

// AES-256-CBC, the end filled up with zeros (the true length is in the header)
class Cbc
{
public:
    Cbc(const QByteArray &key, const QByteArray &iv)
        : m_c(EVP_CIPHER_CTX_new())
    {
        m_ok = m_c && EVP_EncryptInit_ex(m_c.get(), EVP_aes_256_cbc(), nullptr, bytes(key), bytes(iv)) == 1
            && EVP_CIPHER_CTX_set_padding(m_c.get(), 0) == 1;
    }
    bool ok() const { return m_ok; }
    QByteArray update(const QByteArray &in)
    {
        QByteArray out(in.size() + 16, 0);
        int n = 0;
        m_ok = m_ok && EVP_EncryptUpdate(m_c.get(), bytes(out), &n, bytes(in), int(in.size())) == 1;
        m_taken += in.size();
        out.truncate(n);
        return out;
    }
    QByteArray finish()
    {
        const int over = int(m_taken % 16);
        return over ? update(QByteArray(16 - over, 0)) : QByteArray();
    }

private:
    Cipher m_c;
    bool m_ok = false;
    qint64 m_taken = 0;
};

// where a stream is, and how it was encrypted
QByteArray streamInfo(quint64 at, quint64 packed, quint64 size, const QByteArray &salt, const QByteArray &iv, const quint32 *crc)
{
    QByteArray h;
    h += '\x06' + number(at) + number(1) + '\x09' + number(packed) + '\0';
    // one coder with properties, its id 06 F1 07 01
    const QByteArray props = QByteArray(1, char(kCyclesPower | 0x80 | 0x40))
        + QByteArray(1, char((salt.size() - 1) << 4 | (iv.size() - 1))) + salt + iv;
    h += '\x07';
    h += '\x0b' + number(1) + '\0' + number(1) + '\x24' + QByteArray::fromHex("06f10701") + number(quint64(props.size())) + props;
    h += '\x0c' + number(size);
    if (crc) {
        h += '\x0a';
        h += '\x01';
        put<quint32>(h, *crc);
    }
    h += '\0';
    return h;
}

bool writeSevenZip(Writing &w, const QString &password)
{
    const QByteArray salt = randomBytes(16), iv = randomBytes(16), iv2 = randomBytes(16);
    QByteArray key = sevenZipKey(password, salt);
    if (salt.isEmpty() || iv.isEmpty() || iv2.isEmpty() || key.isEmpty())
        return w.fail(u"crypto"_s);
    if (!w.put(QByteArray(32, 0))) // its start is known at the end
        return false;

    Cbc data(key, iv);
    QList<quint32> crcs;
    for (int i = 0; i < w.files.size(); ++i) {
        quint32 crc = 0;
        if (!w.read(i, [&](const QByteArray &piece) {
                crc = crc32(crc, piece);
                return w.put(data.update(piece));
            }))
            return false;
        crcs << crc;
    }
    if (!w.put(data.finish()))
        return false;
    const quint64 packed = quint64(w.out.pos()) - 32;

    // the list of files; the empty ones have no stream
    QByteArray h;
    h += '\x01';
    h += '\x04' + streamInfo(0, packed, quint64(w.total), salt, iv, nullptr);
    QList<int> full;
    for (int i = 0; i < w.files.size(); ++i)
        if (w.sizes[i] > 0)
            full << i;
    h += '\x08';
    h += '\x0d' + number(quint64(full.size()));
    if (full.size() > 1) {
        h += '\x09';
        for (qsizetype k = 0; k + 1 < full.size(); ++k)
            h += number(quint64(w.sizes[full[k]]));
    }
    h += '\x0a';
    h += '\x01';
    for (const int i : std::as_const(full))
        put<quint32>(h, crcs[i]);
    h += '\0';
    h += '\0';

    h += '\x05' + number(quint64(w.files.size()));
    const auto property = [&h](char id, const QByteArray &value) { h += id + number(quint64(value.size())) + value; };
    const qsizetype empty = w.files.size() - full.size();
    if (empty > 0) {
        QByteArray bits((w.files.size() + 7) / 8, 0), all((empty + 7) / 8, 0);
        for (int i = 0; i < w.files.size(); ++i)
            if (w.sizes[i] == 0)
                bits[i / 8] = char(uchar(bits[i / 8]) | (0x80 >> (i % 8)));
        for (qsizetype i = 0; i < empty; ++i)
            all[i / 8] = char(uchar(all[i / 8]) | (0x80 >> (i % 8)));
        property('\x0e', bits);
        property('\x0f', all); // and files, not folders
    }
    QByteArray names(1, 0), times("\x01\0", 2);
    for (int i = 0; i < w.files.size(); ++i) {
        for (const QChar c : w.names[i])
            put<quint16>(names, c.unicode());
        put<quint16>(names, 0);
        // 100 ns since 1601
        put<quint64>(times, quint64(QFileInfo(w.files[i]).lastModified().toMSecsSinceEpoch() + 11644473600000LL) * 10000);
    }
    property('\x11', names);
    property('\x14', times);
    h += '\0';
    h += '\0';

    Cbc list(key, iv2);
    const quint32 listCrc = crc32(0, h);
    QByteArray sealedList = list.update(h);
    sealedList += list.finish();
    OPENSSL_cleanse(key.data(), size_t(key.size()));
    if (!data.ok() || !list.ok())
        return w.fail(u"crypto"_s);
    QByteArray end = '\x17' + streamInfo(packed, quint64(sealedList.size()), quint64(h.size()), salt, iv2, &listCrc);
    end += '\0';
    if (!w.put(sealedList) || !w.put(end))
        return false;

    QByteArray where;
    put<quint64>(where, packed + quint64(sealedList.size()));
    put<quint64>(where, quint64(end.size()));
    put<quint32>(where, crc32(0, end));
    QByteArray start = QByteArray::fromHex("377abcaf271c0004");
    put<quint32>(start, crc32(0, where));
    return (w.out.seek(0) || w.fail(w.out.errorString())) && w.put(start + where);
}

// ------------------------------------------------------------------ zip
// WinZip's AE-2 (https://www.winzip.com/en/support/aes-encryption/), with
// Zip64 (APPNOTE 4.5.3) where a size or a place does not fit in 32 bits.

constexpr quint32 kBig = 0xffffffff;

struct ZipEntry {
    QByteArray name;
    quint32 dosTime = 0;
    quint64 size = 0, packed = 0, at = 0;
};

quint32 dosTime(const QString &file)
{
    const QDateTime t = QFileInfo(file).lastModified();
    const QDate d = t.date();
    if (d.year() < 1980 || d.year() > 2107)
        return 0x210000;
    return quint32((d.year() - 1980) << 25 | d.month() << 21 | d.day() << 16 | t.time().hour() << 11 | t.time().minute() << 5
                   | t.time().second() / 2);
}

QByteArray aesExtra()
{
    QByteArray e;
    put<quint16>(e, 0x9901);
    put<quint16>(e, 7);
    put<quint16>(e, 2); // AE-2: no CRC, which would tell about the contents
    e += "AE";
    e += '\x03'; // 256 bits
    put<quint16>(e, 0); // stored
    return e;
}

bool writeZip(Writing &w, const QString &password)
{
    QByteArray secret = password.toUtf8();
    QList<ZipEntry> entries;
    std::unique_ptr<EVP_MAC, MacDeleter> hmac(EVP_MAC_fetch(nullptr, "HMAC", nullptr));
    if (!hmac)
        return w.fail(u"crypto"_s);
    for (int i = 0; i < w.files.size(); ++i) {
        ZipEntry e{w.names[i].toUtf8(), dosTime(w.files[i]), quint64(w.sizes[i]), quint64(w.sizes[i]) + 16 + 2 + 10,
                   quint64(w.out.pos())};
        const bool big = e.packed >= kBig;
        QByteArray extra = aesExtra();
        if (big) {
            put<quint16>(extra, 1);
            put<quint16>(extra, 16);
            put<quint64>(extra, e.size);
            put<quint64>(extra, e.packed);
        }
        QByteArray h("PK\x03\x04");
        put<quint16>(h, 51);
        put<quint16>(h, 0x801); // encrypted, the name in UTF-8
        put<quint16>(h, 99);
        put<quint32>(h, e.dosTime);
        put<quint32>(h, 0);
        put<quint32>(h, big ? kBig : quint32(e.packed));
        put<quint32>(h, big ? kBig : quint32(e.size));
        put<quint16>(h, quint16(e.name.size()));
        put<quint16>(h, quint16(extra.size()));

        const QByteArray salt = randomBytes(16);
        QByteArray keys(66, 0); // the cipher's, the check's, and two bytes to tell a wrong password
        if (salt.isEmpty()
            || PKCS5_PBKDF2_HMAC_SHA1(secret.constData(), int(secret.size()), bytes(salt), 16, 1000, 66, bytes(keys)) != 1)
            return w.fail(u"crypto"_s);
        if (!w.put(h + e.name + extra + salt + keys.last(2)))
            return false;

        Cipher aes(EVP_CIPHER_CTX_new());
        std::unique_ptr<EVP_MAC_CTX, MacDeleter> mac(EVP_MAC_CTX_new(hmac.get()));
        char sha1[] = "SHA1";
        const OSSL_PARAM params[] = {OSSL_PARAM_construct_utf8_string("digest", sha1, 0), OSSL_PARAM_construct_end()};
        if (!aes || !mac || EVP_EncryptInit_ex(aes.get(), EVP_aes_256_ecb(), nullptr, bytes(keys), nullptr) != 1
            || EVP_CIPHER_CTX_set_padding(aes.get(), 0) != 1 || EVP_MAC_init(mac.get(), bytes(keys) + 32, 32, params) != 1)
            return w.fail(u"crypto"_s);
        // counter mode, but counting from 1 with the lowest byte first, which
        // OpenSSL's own does not do. (Pieces are of 16-byte blocks but the last)
        quint64 counter = 1;
        if (!w.read(i, [&](const QByteArray &piece) {
                const qsizetype blocks = (piece.size() + 15) / 16;
                QByteArray stream(blocks * 16, 0), pad(blocks * 16 + 16, 0);
                for (qsizetype b = 0; b < blocks; ++b)
                    qToLittleEndian(counter++, stream.data() + b * 16);
                int n = 0;
                if (EVP_EncryptUpdate(aes.get(), bytes(pad), &n, bytes(stream), int(stream.size())) != 1 || n != stream.size())
                    return w.fail(u"crypto"_s);
                QByteArray out = piece;
                for (qsizetype k = 0; k < out.size(); ++k)
                    out[k] = char(out[k] ^ pad[k]);
                return EVP_MAC_update(mac.get(), bytes(out), size_t(out.size())) == 1 ? w.put(out) : w.fail(u"crypto"_s);
            }))
            return false;
        QByteArray check(20, 0);
        size_t n = 0;
        if (EVP_MAC_final(mac.get(), bytes(check), &n, 20) != 1)
            return w.fail(u"crypto"_s);
        OPENSSL_cleanse(keys.data(), size_t(keys.size()));
        if (!w.put(check.first(10)))
            return false;
        entries << e;
    }
    OPENSSL_cleanse(secret.data(), size_t(secret.size()));

    const quint64 listAt = quint64(w.out.pos());
    for (const ZipEntry &e : std::as_const(entries)) {
        const bool big = e.packed >= kBig, far = e.at >= kBig;
        QByteArray extra = aesExtra();
        if (big || far) {
            put<quint16>(extra, 1);
            put<quint16>(extra, quint16((big ? 16 : 0) + (far ? 8 : 0)));
            if (big) {
                put<quint64>(extra, e.size);
                put<quint64>(extra, e.packed);
            }
            if (far)
                put<quint64>(extra, e.at);
        }
        QByteArray h("PK\x01\x02");
        put<quint16>(h, 51);
        put<quint16>(h, 51);
        put<quint16>(h, 0x801);
        put<quint16>(h, 99);
        put<quint32>(h, e.dosTime);
        put<quint32>(h, 0);
        put<quint32>(h, big ? kBig : quint32(e.packed));
        put<quint32>(h, big ? kBig : quint32(e.size));
        put<quint16>(h, quint16(e.name.size()));
        put<quint16>(h, quint16(extra.size()));
        h.append(10, 0); // no comment, the first disk, no attributes
        put<quint32>(h, far ? kBig : quint32(e.at));
        if (!w.put(h + e.name + extra))
            return false;
    }
    const quint64 end = quint64(w.out.pos()), count = quint64(entries.size());
    const bool big = listAt >= kBig || end - listAt >= kBig || count >= 0xffff;
    QByteArray h;
    if (big) {
        h += "PK\x06\x06";
        put<quint64>(h, 44);
        put<quint16>(h, 51);
        put<quint16>(h, 51);
        put<quint32>(h, 0);
        put<quint32>(h, 0);
        put<quint64>(h, count);
        put<quint64>(h, count);
        put<quint64>(h, end - listAt);
        put<quint64>(h, listAt);
        h += "PK\x06\x07";
        put<quint32>(h, 0);
        put<quint64>(h, end);
        put<quint32>(h, 1);
    }
    h += "PK\x05\x06";
    put<quint32>(h, 0);
    put<quint16>(h, quint16(std::min<quint64>(count, 0xffff)));
    put<quint16>(h, quint16(std::min<quint64>(count, 0xffff)));
    put<quint32>(h, big ? kBig : quint32(end - listAt));
    put<quint32>(h, big ? kBig : quint32(listAt));
    put<quint16>(h, 0);
    return w.put(h);
}

} // namespace

QStringList sealed::namesInside(const QStringList &files)
{
    QStringList out;
    QSet<QString> taken; // whatever the case: Windows would mix them up
    for (const QString &f : files) {
        const QFileInfo fi(f);
        QString name = fi.fileName();
        const QString suffix = fi.completeBaseName().isEmpty() || fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix();
        const QString base = name.chopped(suffix.size());
        for (int n = 2; taken.contains(name.toLower()); ++n)
            name = base + u" (%1)"_s.arg(n) + suffix;
        taken.insert(name.toLower());
        out << name;
    }
    return out;
}

QString sealed::newPassword()
{
    // (without 0O 1lI: it may be copied out by hand)
    static constexpr QLatin1StringView alphabet("23456789abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ");
    QString p;
    for (int i = 0; i < 20; ++i)
        p += alphabet[QRandomGenerator::system()->bounded(int(alphabet.size()))];
    return p;
}

bool sealed::write(Kind kind, const QStringList &files, const QString &to, const QString &password,
                   const std::atomic_bool &cancelled, const std::function<void(double)> &progress, QString *error)
{
    Writing w{files, namesInside(files), {}, 0, 0, QFile(to), cancelled, progress, {}};
    for (const QString &f : files) {
        if (!QFileInfo(f).isFile())
            w.fail(text(QT_TRANSLATE_NOOP("FileLinks", "There is no file %1")).arg(QFileInfo(f).fileName()));
        w.sizes << QFileInfo(f).size();
        w.total += w.sizes.last();
    }
    bool ok = false;
    if (!w.error.isEmpty())
        ok = false;
    else if (password.isEmpty())
        w.fail(u"no password"_s);
    else if (w.total == 0)
        w.fail(text(QT_TRANSLATE_NOOP("FileLinks", "The files are empty")));
    else if (!w.out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        w.fail(w.out.errorString());
    else
        ok = kind == SevenZip ? writeSevenZip(w, password) : writeZip(w, password);
    w.out.close();
    if (ok && w.out.error() != QFileDevice::NoError)
        ok = w.fail(w.out.errorString());
    if (!ok) {
        QFile::remove(to);
        if (error)
            *error = w.error;
    }
    return ok;
}
