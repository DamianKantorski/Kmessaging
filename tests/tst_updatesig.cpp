#include "updatesig.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <openssl/evp.h>

#include <memory>

using namespace Qt::StringLiterals;

class TestUpdateSig : public QObject
{
    Q_OBJECT

    // RFC 8032's first test key: public knowledge, only for this test
    static std::string sign(const std::string &text)
    {
        const QByteArray secret =
            QByteArray::fromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
        std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
            EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr,
                                         reinterpret_cast<const unsigned char *>(secret.constData()), 32),
            EVP_PKEY_free);
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
        QByteArray sig(64, '\0');
        size_t len = 64;
        if (!key || EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) != 1
            || EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char *>(sig.data()), &len,
                              reinterpret_cast<const unsigned char *>(text.data()), text.size()) != 1)
            return {};
        return sig.toBase64().toStdString();
    }

    const std::string m_name = "Kmessaging-0.7.0-x86_64.AppImage";
    const std::string m_sha = std::string(64, 'a');

private Q_SLOTS:
    void goodSignature()
    {
        const std::string sig = sign(kmupdate::signedText(m_name, m_sha));
        QVERIFY(!sig.empty());
        QVERIFY(kmupdate::verify(m_name, m_sha, sig));
        QVERIFY(kmupdate::verify(m_name, m_sha, "\n " + sig + "\r\n"));
    }

    void refused()
    {
        const std::string sig = sign(kmupdate::signedText(m_name, m_sha));
        // another file, another name (an older version as a newer one)
        QVERIFY(!kmupdate::verify(m_name, std::string(64, 'b'), sig));
        QVERIFY(!kmupdate::verify("Kmessaging-0.8.0-x86_64.AppImage", m_sha, sig));
        QVERIFY(!kmupdate::verify(m_name, m_sha, ""));
        QVERIFY(!kmupdate::verify(m_name, m_sha, "not base64!"));
        QVERIFY(!kmupdate::verify(m_name, m_sha, sig.substr(0, 84)));
        std::string changed = sig;
        changed[10] = changed[10] == 'A' ? 'B' : 'A';
        QVERIFY(!kmupdate::verify(m_name, m_sha, changed));
        // a name that would break out of the signed text, or of the folder
        const std::string bad = "a\nb";
        QVERIFY(!kmupdate::verify(bad, m_sha, sign(kmupdate::signedText(bad, m_sha))));
        QVERIFY(!kmupdate::verify("../x", m_sha, sign(kmupdate::signedText("../x", m_sha))));
    }

    void sha256()
    {
        QTemporaryDir tmp;
        QFile f(tmp.filePath(u"f"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("abc");
        f.close();
        QCOMPARE(kmupdate::sha256File(f.fileName().toStdString()),
                 std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        QCOMPARE(kmupdate::sha256File(tmp.filePath(u"none"_s).toStdString()), std::string());
    }

    void versions()
    {
        QVERIFY(kmupdate::newerVersion("0.10.0", "0.9.9"));
        QVERIFY(kmupdate::newerVersion("0.6.4.1", "0.6.4"));
        QVERIFY(!kmupdate::newerVersion("0.6.4", "0.6.4"));
        QVERIFY(!kmupdate::newerVersion("0.6", "0.6.0"));
        QVERIFY(!kmupdate::newerVersion("0.6.3", "0.6.4"));
        for (const char *bad : {"", "1.", ".1", "1..2", "v1.0", "1.0-rc1", "9999999999"})
            QVERIFY2(!kmupdate::newerVersion(bad, "0.0.1"), bad);
    }
};

QTEST_GUILESS_MAIN(TestUpdateSig)
#include "tst_updatesig.moc"
