// A picture, a film or a voice message, as FFmpeg is given them.
#include "media.h"

#include <QFile>

#include <sys/mman.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    // (a file in memory: FFmpeg opens a path)
    static const int fd = memfd_create("fuzz", 0);
    static const QString path = u"/proc/self/fd/%1"_s.arg(fd);
    if (ftruncate(fd, 0) != 0 || pwrite(fd, data, size, 0) != ssize_t(size))
        return 0;
    const media::Info i = media::probe(path);
    if (i.duration < 0 || i.width < 0 || i.height < 0)
        abort();
    // (a large one only takes long: the decoders are FFmpeg's, and fuzzed there)
    if (i.ok && qint64(i.width) * i.height < 1 << 18) {
        const QImage still = media::stillOf(path, 64);
        if (!still.isNull() && (still.width() > 64 || still.height() > 64))
            abort();
        (void)media::decodeAudio(path, 8000);
    }
    return 0;
}
