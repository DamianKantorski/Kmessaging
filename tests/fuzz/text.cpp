// What comes as text from a stranger or a paste: cookies, links, a page's head,
// a skin's colours, a report's lines.
#include "bridge/cookies.h"
#include "linkpreviews.h"
#include "openable.h"
#include "report/redact.h"
#include "skinscheme.h"

#include <cstdlib>

using namespace Qt::StringLiterals;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return 0;
    const QByteArray raw(reinterpret_cast<const char *>(data) + 1, qsizetype(size) - 1);
    const QString text = QString::fromUtf8(raw);
    switch (data[0] % 5) {
    case 0:
        (void)cookiesFrom(text);
        break;
    case 1: {
        const QUrl url(LinkPreviews::firstUrl(text));
        // what a preview may fetch can always be opened, and is on the web
        if (LinkPreviews::safeUrl(url) && !openable(url))
            abort();
        (void)LinkPreviews::safeUrl(QUrl(text));
        (void)openable(QUrl(text));
        break;
    }
    case 2:
        (void)LinkPreviews::parseHtml(raw, QUrl(u"https://example.com/a/"_s));
        break;
    case 3: {
        const auto scheme = skinscheme::parseColorsFile(raw);
        (void)skinscheme::few(scheme);
        (void)skinscheme::parseColorsFile(skinscheme::writeColorsFile(scheme, text.left(50)));
        break;
    }
    case 4: {
        static const Redactor redactor(QByteArray("fuzz"));
        // (a secret after whatever it was)
        if (redactor.text(text + u"\nCookie: a=1; xs=S3CRETS3CRET"_s).contains("S3CRET"_L1))
            abort();
        break;
    }
    }
    return 0;
}
