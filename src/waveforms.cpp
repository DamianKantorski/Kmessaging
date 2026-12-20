// SPDX-License-Identifier: GPL-3.0-or-later
#include "waveforms.h"

#include "media.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <cmath>

namespace {
// bars kept per file: plenty for any width they are drawn at
constexpr int kStored = 100;
// the shortest bar, so silence still shows as a row of dots
constexpr double kFloor = 0.12;
}

Waveforms::Waveforms(QObject *parent)
    : QObject(parent)
{
}

QList<int> Waveforms::peaks(const QByteArray &pcm16, int count)
{
    const auto *s = reinterpret_cast<const qint16 *>(pcm16.constData());
    const qsizetype n = pcm16.size() / 2;
    if (n <= 0 || count <= 0)
        return {};
    QList<int> out(count, 0);
    int top = 1;
    for (int i = 0; i < count; ++i) {
        const qsizetype from = i * n / count;
        const qsizetype to = std::max(from + 1, std::min(n, (i + 1) * n / count));
        int p = 0;
        for (qsizetype j = from; j < to; ++j)
            p = std::max(p, std::abs(int(s[j])));
        out[i] = p;
        top = std::max(top, p);
    }
    for (int &v : out)
        v = std::clamp(v * 100 / top, 0, 100);
    return out;
}

QVariantList Waveforms::levels(const QVariantList &wave, const QString &path, int count)
{
    if (count <= 0)
        return {};
    QList<int> src;
    src.reserve(wave.size());
    for (const QVariant &v : wave)
        src.append(v.toInt());
    if (src.isEmpty() || std::all_of(src.cbegin(), src.cend(), [](int v) { return v <= 0; })) {
        src.clear();
        if (!path.isEmpty()) {
            const auto it = m_files.constFind(path);
            if (it != m_files.cend())
                src = *it;
            else
                compute(path);
        }
    }
    if (src.isEmpty())
        return {};

    // count bars from however many there are: the loudest in each stretch
    // (or the nearest one, with fewer than count)
    const qsizetype n = src.size();
    QList<double> bars(count, 0);
    double top = 0;
    for (int i = 0; i < count; ++i) {
        qsizetype from = i * n / count;
        qsizetype to = std::max(from + 1, (i + 1) * n / count);
        int p = 0;
        for (qsizetype j = from; j < to && j < n; ++j)
            p = std::max(p, src.at(j));
        bars[i] = p;
        top = std::max(top, double(p));
    }
    QVariantList out;
    out.reserve(count);
    for (double b : std::as_const(bars))
        out.append(top > 0 ? kFloor + (1.0 - kFloor) * b / top : kFloor);
    return out;
}

void Waveforms::compute(const QString &path)
{
    if (m_running.contains(path) || !QFileInfo::exists(path))
        return;
    m_running.insert(path);
    QPointer<Waveforms> self(this);
    QThreadPool::globalInstance()->start([self, path] {
        const QList<int> p = peaks(media::decodeAudio(path, 8000), kStored);
        QMetaObject::invokeMethod(qApp, [self, path, p] {
            if (!self)
                return;
            self->m_running.remove(path);
            // (an unreadable file gets an empty entry: not tried again)
            self->m_files.insert(path, p);
            ++self->m_revision;
            Q_EMIT self->revisionChanged();
        });
    });
}
