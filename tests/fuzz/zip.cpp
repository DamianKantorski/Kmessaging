// A skin somebody sent, or the archive of an update.
#include "zip.h"

#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    constexpr qint64 most = 1 << 20;
    const auto files = zip::read(QByteArray(reinterpret_cast<const char *>(data), qsizetype(size)), 20, most);
    if (!files)
        return 0;
    qint64 total = 0;
    for (const zip::Entry &e : *files)
        total += e.data.size();
    if (files->size() > 20 || total > most)
        abort();
    // what was read can be written, and is the same read again
    const auto again = zip::read(zip::write(*files), 20, most);
    if (!again || again->size() != files->size())
        abort();
    for (qsizetype i = 0; i < files->size(); ++i)
        // (fromUtf8() takes one byte order mark off the front of a name)
        if (again->at(i).data != files->at(i).data || (again->at(i).name != files->at(i).name && !files->at(i).name.startsWith(QChar(0xfeff))))
            abort();
    return 0;
}
