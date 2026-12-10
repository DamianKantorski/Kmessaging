#include "pbconvert.h"

#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>
#include <google/protobuf/reflection.h>

#include <QByteArray>
#include <QVariantList>

#include <cmath>
#include <limits>

using google::protobuf::FieldDescriptor;
using google::protobuf::Message;
using google::protobuf::Reflection;

namespace pb {
namespace {

QString qs(std::string_view s)
{
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}

QVariant enumToVariant(const FieldDescriptor *f, int value)
{
    const auto *ev = f->enum_type()->FindValueByNumber(value);
    if (ev)
        return qs(ev->name());
    return value;
}

QVariant bytesToVariant(const FieldDescriptor *f, const std::string &b)
{
    if (f->name() == "waveform") {
        QVariantList l;
        l.reserve(qsizetype(b.size()));
        for (unsigned char c : b)
            l.append(int(c));
        return l;
    }
    return QByteArray(b.data(), qsizetype(b.size()));
}

QVariant singular(const Message &m, const Reflection *r, const FieldDescriptor *f)
{
    switch (f->cpp_type()) {
    case FieldDescriptor::CPPTYPE_INT32: return r->GetInt32(m, f);
    case FieldDescriptor::CPPTYPE_INT64: return qint64(r->GetInt64(m, f));
    case FieldDescriptor::CPPTYPE_UINT32: return r->GetUInt32(m, f);
    case FieldDescriptor::CPPTYPE_UINT64: return quint64(r->GetUInt64(m, f));
    case FieldDescriptor::CPPTYPE_DOUBLE: return r->GetDouble(m, f);
    case FieldDescriptor::CPPTYPE_FLOAT: return r->GetFloat(m, f);
    case FieldDescriptor::CPPTYPE_BOOL: return r->GetBool(m, f);
    case FieldDescriptor::CPPTYPE_ENUM: return enumToVariant(f, r->GetEnumValue(m, f));
    case FieldDescriptor::CPPTYPE_STRING: {
        std::string scratch;
        const std::string &s = r->GetStringReference(m, f, &scratch);
        if (f->type() == FieldDescriptor::TYPE_BYTES)
            return bytesToVariant(f, s);
        return QString::fromStdString(s);
    }
    case FieldDescriptor::CPPTYPE_MESSAGE: return toVariant(r->GetMessage(m, f));
    }
    return {};
}

QVariant repeatedAt(const Message &m, const Reflection *r, const FieldDescriptor *f, int i)
{
    switch (f->cpp_type()) {
    case FieldDescriptor::CPPTYPE_INT32: return r->GetRepeatedInt32(m, f, i);
    case FieldDescriptor::CPPTYPE_INT64: return qint64(r->GetRepeatedInt64(m, f, i));
    case FieldDescriptor::CPPTYPE_UINT32: return r->GetRepeatedUInt32(m, f, i);
    case FieldDescriptor::CPPTYPE_UINT64: return quint64(r->GetRepeatedUInt64(m, f, i));
    case FieldDescriptor::CPPTYPE_DOUBLE: return r->GetRepeatedDouble(m, f, i);
    case FieldDescriptor::CPPTYPE_FLOAT: return r->GetRepeatedFloat(m, f, i);
    case FieldDescriptor::CPPTYPE_BOOL: return r->GetRepeatedBool(m, f, i);
    case FieldDescriptor::CPPTYPE_ENUM: return enumToVariant(f, r->GetRepeatedEnumValue(m, f, i));
    case FieldDescriptor::CPPTYPE_STRING: {
        std::string scratch;
        const std::string &s = r->GetRepeatedStringReference(m, f, i, &scratch);
        if (f->type() == FieldDescriptor::TYPE_BYTES)
            return QByteArray(s.data(), qsizetype(s.size()));
        return QString::fromStdString(s);
    }
    case FieldDescriptor::CPPTYPE_MESSAGE: return toVariant(r->GetRepeatedMessage(m, f, i));
    }
    return {};
}

bool setSingular(Message *m, const Reflection *r, const FieldDescriptor *f, const QVariant &v, QString *err);

bool toInt64(const QVariant &v, qint64 *out)
{
    if (v.metaType().id() == QMetaType::Double || v.metaType().id() == QMetaType::Float) {
        const double d = v.toDouble();
        // a fraction is cut off, as before (QML hands over sizes and times as
        // numbers); what can't be an integer at all is refused
        if (!std::isfinite(d)
            || static_cast<long double>(d) < static_cast<long double>(std::numeric_limits<qint64>::min())
            || static_cast<long double>(d) >= 9223372036854775808.0L)
            return false;
        *out = static_cast<qint64>(std::trunc(d));
        return true;
    }
    bool ok = false;
    const qint64 value = v.toLongLong(&ok);
    if (ok)
        *out = value;
    return ok;
}

bool toUInt64(const QVariant &v, quint64 *out)
{
    if (v.metaType().id() == QMetaType::Double || v.metaType().id() == QMetaType::Float) {
        const double d = v.toDouble();
        // Above 2^53 a JavaScript Number no longer represents every integer.
        if (!std::isfinite(d) || d < 0 || d > 9007199254740991.0)
            return false;
        *out = static_cast<quint64>(std::trunc(d));
        return true;
    }
    bool ok = false;
    const quint64 value = v.toULongLong(&ok);
    if (ok)
        *out = value;
    return ok;
}

bool enumFromVariant(const FieldDescriptor *f, const QVariant &v, int *out, QString *err)
{
    if (v.typeId() == QMetaType::QString) {
        const QByteArray name = v.toString().toUtf8();
        const auto *ev = f->enum_type()->FindValueByName(std::string_view(name.constData(), size_t(name.size())));
        if (!ev) {
            *err = QStringLiteral("unknown enum value %1 for %2").arg(v.toString(), qs(f->full_name()));
            return false;
        }
        *out = ev->number();
        return true;
    }
    bool ok = false;
    *out = v.toInt(&ok);
    if (!ok)
        *err = QStringLiteral("bad enum value for %1").arg(qs(f->full_name()));
    return ok;
}

bool addRepeated(Message *m, const Reflection *r, const FieldDescriptor *f, const QVariant &v, QString *err)
{
    qint64 i = 0;
    switch (f->cpp_type()) {
    case FieldDescriptor::CPPTYPE_INT32:
        if (!toInt64(v, &i) || i < std::numeric_limits<int32_t>::min() || i > std::numeric_limits<int32_t>::max()) break;
        r->AddInt32(m, f, int32_t(i));
        return true;
    case FieldDescriptor::CPPTYPE_INT64:
        if (!toInt64(v, &i)) break;
        r->AddInt64(m, f, i);
        return true;
    case FieldDescriptor::CPPTYPE_UINT32:
        if (!toInt64(v, &i) || i < 0 || quint64(i) > std::numeric_limits<uint32_t>::max()) break;
        r->AddUInt32(m, f, uint32_t(i));
        return true;
    case FieldDescriptor::CPPTYPE_UINT64: {
        quint64 u = 0;
        if (!toUInt64(v, &u)) break;
        r->AddUInt64(m, f, u);
        return true;
    }
    case FieldDescriptor::CPPTYPE_DOUBLE: r->AddDouble(m, f, v.toDouble()); return true;
    case FieldDescriptor::CPPTYPE_FLOAT: r->AddFloat(m, f, v.toFloat()); return true;
    case FieldDescriptor::CPPTYPE_BOOL: r->AddBool(m, f, v.toBool()); return true;
    case FieldDescriptor::CPPTYPE_ENUM: {
        int e = 0;
        if (!enumFromVariant(f, v, &e, err)) return false;
        r->AddEnumValue(m, f, e);
        return true;
    }
    case FieldDescriptor::CPPTYPE_STRING:
        if (v.typeId() == QMetaType::QByteArray)
            r->AddString(m, f, v.toByteArray().toStdString());
        else
            r->AddString(m, f, v.toString().toStdString());
        return true;
    case FieldDescriptor::CPPTYPE_MESSAGE:
        return fromVariant(v.toMap(), r->AddMessage(m, f), err);
    }
    *err = QStringLiteral("bad value for %1").arg(qs(f->full_name()));
    return false;
}

bool setSingular(Message *m, const Reflection *r, const FieldDescriptor *f, const QVariant &v, QString *err)
{
    qint64 i = 0;
    switch (f->cpp_type()) {
    case FieldDescriptor::CPPTYPE_INT32:
        if (!toInt64(v, &i) || i < std::numeric_limits<int32_t>::min() || i > std::numeric_limits<int32_t>::max()) break;
        r->SetInt32(m, f, int32_t(i));
        return true;
    case FieldDescriptor::CPPTYPE_INT64:
        if (!toInt64(v, &i)) break;
        r->SetInt64(m, f, i);
        return true;
    case FieldDescriptor::CPPTYPE_UINT32:
        if (!toInt64(v, &i) || i < 0 || quint64(i) > std::numeric_limits<uint32_t>::max()) break;
        r->SetUInt32(m, f, uint32_t(i));
        return true;
    case FieldDescriptor::CPPTYPE_UINT64: {
        quint64 u = 0;
        if (!toUInt64(v, &u)) break;
        r->SetUInt64(m, f, u);
        return true;
    }
    case FieldDescriptor::CPPTYPE_DOUBLE: r->SetDouble(m, f, v.toDouble()); return true;
    case FieldDescriptor::CPPTYPE_FLOAT: r->SetFloat(m, f, v.toFloat()); return true;
    case FieldDescriptor::CPPTYPE_BOOL: r->SetBool(m, f, v.toBool()); return true;
    case FieldDescriptor::CPPTYPE_ENUM: {
        int e = 0;
        if (!enumFromVariant(f, v, &e, err)) return false;
        r->SetEnumValue(m, f, e);
        return true;
    }
    case FieldDescriptor::CPPTYPE_STRING:
        if (v.typeId() == QMetaType::QByteArray)
            r->SetString(m, f, v.toByteArray().toStdString());
        else
            r->SetString(m, f, v.toString().toStdString());
        return true;
    case FieldDescriptor::CPPTYPE_MESSAGE:
        // an empty map still selects the arm / sets the field (e.g. `latest: {}`)
        return fromVariant(v.toMap(), r->MutableMessage(m, f), err);
    }
    *err = QStringLiteral("bad value for %1").arg(qs(f->full_name()));
    return false;
}

} // namespace

QVariantMap toVariant(const Message &m)
{
    QVariantMap out;
    const auto *d = m.GetDescriptor();
    const auto *r = m.GetReflection();

    for (int i = 0; i < d->real_oneof_decl_count(); ++i) {
        const auto *o = d->real_oneof_decl(i);
        const auto *set = r->GetOneofFieldDescriptor(m, o);
        out.insert(qs(o->name()) + QStringLiteral("_case"), set ? qs(set->name()) : QString());
    }

    for (int i = 0; i < d->field_count(); ++i) {
        const auto *f = d->field(i);
        const QString name = qs(f->name());
        if (f->is_repeated()) {
            const int n = r->FieldSize(m, f);
            QVariantList l;
            l.reserve(n);
            for (int j = 0; j < n; ++j)
                l.append(repeatedAt(m, r, f, j));
            out.insert(name, l);
            continue;
        }
        if (f->real_containing_oneof() || f->cpp_type() == FieldDescriptor::CPPTYPE_MESSAGE) {
            if (!r->HasField(m, f))
                continue;
        }
        out.insert(name, singular(m, r, f));
    }
    return out;
}

bool fromVariant(const QVariantMap &map, Message *m, QString *err)
{
    const auto *d = m->GetDescriptor();
    const auto *r = m->GetReflection();
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        const QByteArray key = it.key().toUtf8();
        const auto *f = d->FindFieldByName(std::string_view(key.constData(), size_t(key.size())));
        if (!f) {
            *err = QStringLiteral("%1 has no field %2").arg(qs(d->full_name()), it.key());
            return false;
        }
        const QVariant &v = it.value();
        if (f->is_repeated()) {
            const QVariantList l = v.toList();
            for (const QVariant &e : l)
                if (!addRepeated(m, r, f, e, err))
                    return false;
            continue;
        }
        if (!setSingular(m, r, f, v, err))
            return false;
    }
    return true;
}

} // namespace pb
