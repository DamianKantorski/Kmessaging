#include "links/sealed.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

// The archives are ours to write and others' to read: opened with 7-Zip's own
// program where there is one.
class TestSealed : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    const std::atomic_bool m_go = false;

    QString file(const QString &name, const QByteArray &data)
    {
        const QString path = m_tmp.filePath(name);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
            return {};
        return path;
    }
    static QByteArray noise(int n)
    {
        QByteArray b(n, 0);
        quint32 x = 12345;
        for (char &c : b) {
            x = x * 1664525 + 1013904223;
            c = char(x >> 24);
        }
        return b;
    }
    static int run(const QString &program, const QStringList &args, QByteArray *out = nullptr)
    {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(program, args);
        if (!p.waitForFinished(60000))
            return -1;
        if (out)
            *out = p.readAll();
        return p.exitCode();
    }

private Q_SLOTS:
    void names()
    {
        QCOMPARE(sealed::namesInside({u"/a/x.jpg"_s, u"/b/x.jpg"_s, u"/c/X.JPG"_s, u"/a/.conf"_s, u"/b/.conf"_s, u"/a/plik"_s, u"/b/plik"_s}),
                 (QStringList{u"x.jpg"_s, u"x (2).jpg"_s, u"X (3).JPG"_s, u".conf"_s, u".conf (2)"_s, u"plik"_s, u"plik (2)"_s}));
    }

    void passwords()
    {
        const QString a = sealed::newPassword();
        QCOMPARE(a.size(), 20);
        QVERIFY(a != sealed::newPassword());
    }

    void opened_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("password");
        QTest::addColumn<int>("level");
        for (const int kind : {int(sealed::SevenZip), int(sealed::Zip)}) {
            const char *name = kind == sealed::Zip ? "zip" : "7z";
            QTest::addRow("%s", name) << kind << u"Haslo-123"_s << 0;
            QTest::addRow("%s, not ASCII", name) << kind << u"zażółć gęślą"_s << 2;
            QTest::addRow("%s, fast", name) << kind << u"Haslo-123"_s << 1;
            QTest::addRow("%s, best", name) << kind << u"Haslo-123"_s << 3;
        }
        QTest::addRow("plain") << int(sealed::Plain) << QString() << 2;
        QTest::addRow("plain, stored") << int(sealed::Plain) << QString() << 0;
    }
    void opened()
    {
        QFETCH(int, kind);
        QFETCH(QString, password);
        QFETCH(int, level);
        const QString seven = QStandardPaths::findExecutable(u"7z"_s);
        if (seven.isEmpty())
            QSKIP("no 7z here");
        // more than one piece, a length that is no whole block, none at all,
        // the same name twice
        // (and one that gets smaller, more than one piece of it too)
        QByteArray words;
        for (int i = 0; words.size() < (1 << 20) + 12345; ++i)
            words += "wiersz " + QByteArray::number(i) + '\n';
        const QHash<QString, QByteArray> what{{u"big.bin"_s, noise((1 << 20) * 2 + 7)}, {u"words.csv"_s, words},
                                              {u"zdjęcie 📷.txt"_s, "zawartosc"},
                                              {u"empty"_s, {}},
                                              {u"zdjęcie 📷 (2).txt"_s, "0123456789abcdef"}};
        const QStringList in{file(u"in/words.csv"_s, words), file(u"in/big.bin"_s, what[u"big.bin"_s]), file(u"in/zdjęcie 📷.txt"_s, what[u"zdjęcie 📷.txt"_s]),
                             file(u"in/empty"_s, {}), file(u"in/other/zdjęcie 📷.txt"_s, what[u"zdjęcie 📷 (2).txt"_s])};
        const QString to = m_tmp.filePath(kind == sealed::SevenZip ? u"a.7z"_s : u"a.zip"_s);
        QString error;
        double last = 0;
        QVERIFY2(sealed::write(sealed::Kind(kind), in, to, password, sealed::Level(level), m_go, [&](double f) { last = f; }, &error), qPrintable(error));
        QCOMPARE(last, 1.0);

        QByteArray said;
        const QString out = m_tmp.filePath(u"out"_s);
        QDir(out).removeRecursively();
        QVERIFY2(run(seven, {u"x"_s, u"-y"_s, u"-p"_s + password, u"-o"_s + out, to}, &said) == 0, said.constData());
        QCOMPARE(QDir(out).entryList(QDir::Files | QDir::Hidden).size(), 5);
        for (auto it = what.cbegin(); it != what.cend(); ++it) {
            QFile f(out + u'/' + it.key());
            QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(it.key()));
            QCOMPARE(f.readAll(), it.value());
        }
        const qint64 all = noise((1 << 20) * 2 + 7).size() + words.size(), got = QFileInfo(to).size();
        QVERIFY2(level > 0 ? got < all - words.size() / 2 : got > all, qPrintable(QString::number(got)));
        if (kind == sealed::Plain) {
            // Python's own reader checks every checksum
            if (const QString python = QStandardPaths::findExecutable(u"python3"_s); !python.isEmpty())
                QVERIFY2(run(python, {u"-c"_s, u"import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); sys.exit(z.testzip() is not None or len(z.namelist())!=5)"_s, to}, &said) == 0, said.constData());
            return;
        }
        // not with another password; and a .7z does not tell the names
        QVERIFY(run(seven, {u"t"_s, u"-pwrong"_s, to}) != 0);
        run(seven, {u"l"_s, u"-pwrong"_s, to}, &said);
        QCOMPARE(said.contains("big.bin"), kind == sealed::Zip);
        QFile raw(to);
        QVERIFY(raw.open(QIODevice::ReadOnly));
        QVERIFY(!raw.readAll().contains("zawartosc"));
    }

    void worth()
    {
        QVERIFY(!sealed::worthPacking({file(u"noise"_s, noise(300000)), file(u"nothing"_s, {})}));
        QVERIFY(sealed::worthPacking({file(u"noise"_s, noise(300000)), file(u"text"_s, QByteArray("slowo ").repeated(1000))}));
    }

    void refused()
    {
        const QString to = m_tmp.filePath(u"no.7z"_s);
        QString error;
        QVERIFY(!sealed::write(sealed::SevenZip, {m_tmp.filePath(u"none"_s), file(u"some"_s, "x")}, to, u"p"_s, sealed::Normal, m_go, {}, &error));
        QVERIFY(!sealed::write(sealed::Zip, {file(u"some"_s, "x")}, to, {}, sealed::Normal, m_go, {}, &error));
        const std::atomic_bool stop = true;
        QVERIFY(!sealed::write(sealed::SevenZip, {file(u"some"_s, "x")}, to, u"p"_s, sealed::Normal, stop, {}, &error));
        QVERIFY(!QFile::exists(to));
    }
};

QTEST_GUILESS_MAIN(TestSealed)
#include "tst_sealed.moc"
