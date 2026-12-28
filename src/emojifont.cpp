#include "emojifont.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QGlyphRun>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextLayout>

using namespace Qt::StringLiterals;

namespace emojifont {

namespace {

QString s_own; // the own set's family while it is on

constexpr QChar kJoiner(0x200d);

// person (joined by nothing, a heart, a kiss or a handshake) person ...
const QString &familyPattern()
{
    static const QString person =
        uR"((?:[\x{1F466}-\x{1F469}\x{1F9D1}\x{1F9D2}][\x{1F3FB}-\x{1F3FF}]?))"_s;
    static const QString p = person + uR"((?:\x{200D}(?:\x{2764}\x{FE0F}?\x{200D}(?:\x{1F48B}\x{200D})?|\x{1F91D}\x{200D})?)"_s
        + person + u")+"_s;
    return p;
}

QString systemFamily()
{
#ifdef Q_OS_WIN
    return u"Segoe UI Emoji"_s;
#else
    static const QString f = QFontInfo(QFont(u"emoji"_s)).family();
    return f;
#endif
}

#ifdef KMESSAGING_OWN_EMOJI
// Where Qt takes the own set from. Out of the program's resources FreeType gets
// a copy of all 9 MB in every thread that draws with it (three or four of
// them); a file on the disk is mapped, once for all. So it is written there
// once, for each version of the font; where it can't be, the resource it is.
QString fontFile()
{
    const QString built = u":/emoji-font/FluentEmoji.ttf"_s;
#ifdef Q_OS_WIN
    // DirectWrite, not FreeType
    return built;
#else
    // (a folder for each flavour: the other one may be running, on its own font)
    const QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/emoji-font/" KMESSAGING_EXE ""_s);
    const QString name = u"FluentEmoji-" KMESSAGING_EMOJI_HASH ".ttf"_s;
    const QString path = dir.filePath(name);
    QFile in(built);
    if (QFileInfo(path).size() == in.size())
        return path;
    QSaveFile out(path);
    if (!dir.mkpath(u"."_s) || !in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)
        || out.write(in.readAll()) != in.size() || !out.commit())
        return built;
    // an earlier version's
    const auto files = dir.entryList(QDir::Files);
    for (const QString &f : files)
        if (f != name)
            QFile::remove(dir.filePath(f));
    return path;
#endif
}
#endif

} // namespace

bool available()
{
#ifdef KMESSAGING_OWN_EMOJI
    return true;
#else
    return false;
#endif
}

bool use(bool own)
{
#ifdef KMESSAGING_OWN_EMOJI
    // (asked for before the own set is the one "emoji" could mean)
    systemFamily();
    static QStringList families;
    if (own && families.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(fontFile());
        families = QFontDatabase::applicationFontFamilies(id);
        if (families.isEmpty())
            return false;
    }
    if (own == !s_own.isEmpty())
        return true;
    s_own = own ? families.constFirst() : QString();
    QFontDatabase::setApplicationEmojiFontFamilies(own ? families : QStringList());
    // Qt lays only new text out with it: what is on the screen again too
    Q_EMIT qGuiApp->fontDatabaseChanged();
    return true;
#else
    return !own;
#endif
}

bool isFamily(const QString &emoji)
{
    static const QRegularExpression re(QRegularExpression::anchoredPattern(familyPattern()));
    return emoji.contains(kJoiner) && re.match(emoji).hasMatch();
}

QString familyFor(const QString &emoji)
{
    if (s_own.isEmpty())
        return u"emoji"_s;
    return isFamily(emoji) ? systemFamily() : s_own;
}

bool drawn(const QString &emoji)
{
    QFont font(familyFor(emoji));
    font.setPixelSize(24);
    QTextLayout layout(emoji, font);
    layout.beginLayout();
    layout.createLine();
    layout.endLayout();
    qsizetype glyphs = 0;
    for (const QGlyphRun &run : layout.glyphRuns()) {
        const QList<quint32> indexes = run.glyphIndexes();
        if (indexes.contains(0u))
            return false;
        glyphs += indexes.size();
    }
    return glyphs == 1 || (glyphs > 1 && !emoji.contains(kJoiner));
}

QString withSystemFamilies(const QString &html, const QString &systemFamily)
{
    if (!html.contains(kJoiner))
        return html;
    // (a tag is stepped over whole: an address may hold one too)
    static const QRegularExpression re(u"<[^>]*>|("_s + familyPattern() + u")"_s);
    QString out;
    qsizetype at = 0;
    for (auto it = re.globalMatch(html); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (!m.hasCaptured(1))
            continue;
        out += QStringView(html).mid(at, m.capturedStart() - at);
        out += u"<span style=\"font-family:'%1'\">"_s.arg(systemFamily) + m.captured(1) + u"</span>"_s;
        at = m.capturedEnd();
    }
    if (at == 0)
        return html;
    return out + QStringView(html).mid(at);
}

QString html(const QString &html)
{
    return s_own.isEmpty() ? html : withSystemFamilies(html, systemFamily());
}

} // namespace emojifont
