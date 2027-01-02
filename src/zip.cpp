#include "zip.h"

#include <QtEndian>

#include <zlib.h>

namespace
{
constexpr quint32 kLocal = 0x04034b50, kCentral = 0x02014b50, kEnd = 0x06054b50;
constexpr quint16 kUtf8 = 1 << 11;

quint16 u16(const QByteArray &b, qint64 at) { return qFromLittleEndian<quint16>(b.constData() + at); }
quint32 u32(const QByteArray &b, qint64 at) { return qFromLittleEndian<quint32>(b.constData() + at); }

void put16(QByteArray &b, quint16 v)
{
    v = qToLittleEndian(v);
    b.append(reinterpret_cast<const char *>(&v), 2);
}
void put32(QByteArray &b, quint32 v)
{
    v = qToLittleEndian(v);
    b.append(reinterpret_cast<const char *>(&v), 4);
}

quint32 crc(const QByteArray &d)
{
    return quint32(crc32(0, reinterpret_cast<const Bytef *>(d.constData()), uInt(d.size())));
}

// raw deflate, to exactly `size` bytes
bool inflateRaw(const QByteArray &in, qsizetype size, QByteArray *out)
{
    z_stream z{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
        return false;
    out->resize(size + 1);   // one over, to notice more than was announced
    z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    z.avail_in = uInt(in.size());
    z.next_out = reinterpret_cast<Bytef *>(out->data());
    z.avail_out = uInt(out->size());
    const int r = inflate(&z, Z_FINISH);
    const auto total = qsizetype(z.total_out);
    inflateEnd(&z);
    out->resize(size);
    return r == Z_STREAM_END && total == size;
}

bool deflateRaw(const QByteArray &in, QByteArray *out)
{
    z_stream z{};
    if (deflateInit2(&z, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return false;
    out->resize(qsizetype(deflateBound(&z, uLong(in.size()))));
    z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    z.avail_in = uInt(in.size());
    z.next_out = reinterpret_cast<Bytef *>(out->data());
    z.avail_out = uInt(out->size());
    const int r = deflate(&z, Z_FINISH);
    out->resize(qsizetype(z.total_out));
    deflateEnd(&z);
    return r == Z_STREAM_END;
}
}

bool zip::each(const QByteArray &a, int maxFiles, qint64 maxBytes, const std::function<bool(const Entry &)> &take)
{
    // the end record: 22 bytes, then a comment of up to 64 KB
    qint64 end = -1;
    for (qint64 i = a.size() - 22; i >= 0 && i >= a.size() - 22 - 0xffff; --i) {
        if (u32(a, i) == kEnd) {
            end = i;
            break;
        }
    }
    if (end < 0)
        return false;
    const int count = u16(a, end + 10);
    qint64 at = u32(a, end + 16);
    qint64 total = 0;
    int files = 0;
    for (int i = 0; i < count; ++i) {
        if (at + 46 > a.size() || u32(a, at) != kCentral)
            return false;
        const quint16 flags = u16(a, at + 8), method = u16(a, at + 10);
        const quint32 sum = u32(a, at + 16);
        const qint64 packed = u32(a, at + 20), size = u32(a, at + 24);
        const qint64 nameLen = u16(a, at + 28), next = at + 46 + nameLen + u16(a, at + 30) + u16(a, at + 32);
        const qint64 local = u32(a, at + 42);
        if (at + 46 + nameLen > a.size())
            return false;
        const QByteArray name = a.mid(at + 46, nameLen);
        at = next;
        if (name.endsWith('/'))
            continue;
        total += size;
        if ((flags & 1) || files >= maxFiles || total > maxBytes)
            return false;
        if (local + 30 > a.size() || u32(a, local) != kLocal)
            return false;
        const qint64 data = local + 30 + u16(a, local + 26) + u16(a, local + 28);
        if (data + packed > a.size())
            return false;
        // (deflate makes 1032 bytes of one at most: memory is not taken on the
        // word of a header)
        if (method == 8 && size > packed * 1032 + 1032)
            return false;
        Entry e{QString::fromUtf8(name), {}};
        if (method == 0) {
            if (packed != size)
                return false;
            e.data = a.mid(data, size);
        } else if (method != 8 || !inflateRaw(a.mid(data, packed), size, &e.data)) {
            return false;
        }
        if (crc(e.data) != sum)
            return false;
        ++files;
        if (!take(e))
            return false;
    }
    return true;
}

std::optional<QList<zip::Entry>> zip::read(const QByteArray &archive, int maxFiles, qint64 maxBytes)
{
    QList<Entry> out;
    if (!each(archive, maxFiles, maxBytes, [&out](const Entry &e) {
            out.append(e);
            return true;
        }))
        return std::nullopt;
    return out;
}

QByteArray zip::write(const QList<Entry> &entries)
{
    QByteArray out, central;
    // 1 January 2026, 00:00 (the same content gives the same file)
    const quint16 time = 0, date = ((2026 - 1980) << 9) | (1 << 5) | 1;
    for (const Entry &e : entries) {
        const QByteArray name = e.name.toUtf8();
        QByteArray packed;
        const bool deflated = deflateRaw(e.data, &packed) && packed.size() < e.data.size();
        if (!deflated)
            packed = e.data;
        QByteArray common;   // what both headers say
        put16(common, 20);
        put16(common, kUtf8);
        put16(common, deflated ? 8 : 0);
        put16(common, time);
        put16(common, date);
        put32(common, crc(e.data));
        put32(common, quint32(packed.size()));
        put32(common, quint32(e.data.size()));
        put16(common, quint16(name.size()));
        put16(common, 0);
        put32(central, kCentral);
        put16(central, 20);
        central += common;
        put16(central, 0);   // comment
        put16(central, 0);   // disk
        put16(central, 0);
        put32(central, 0);
        put32(central, quint32(out.size()));
        central += name;
        put32(out, kLocal);
        out += common + name + packed;
    }
    const quint32 at = quint32(out.size());
    out += central;
    put32(out, kEnd);
    put16(out, 0);
    put16(out, 0);
    put16(out, quint16(entries.size()));
    put16(out, quint16(entries.size()));
    put32(out, quint32(central.size()));
    put32(out, at);
    put16(out, 0);
    return out;
}
