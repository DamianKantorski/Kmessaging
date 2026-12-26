#include "seal.h"

#include <QString>

#include <openssl/bio.h>
#include <openssl/err.h>
// (before cms.h, which declares its PEM functions only then)
#include <openssl/pem.h>

#include <openssl/cms.h>
#include <openssl/rsa.h>

#include <memory>

namespace
{
template<auto Free> struct With {
    template<typename T> void operator()(T *p) const { Free(p); }
};
using Bio = std::unique_ptr<BIO, With<BIO_free_all>>;
using Cert = std::unique_ptr<X509, With<X509_free>>;
using Cms = std::unique_ptr<CMS_ContentInfo, With<CMS_ContentInfo_free>>;
}

QByteArray seal(const QByteArray &data, const QByteArray &certificatePem, QString *error)
{
    const auto failed = [error](const char *what) {
        char text[256] = "";
        ERR_error_string_n(ERR_get_error(), text, sizeof text);
        *error = QString::fromLatin1(what) + QStringLiteral(": ") + QString::fromLatin1(text);
        return QByteArray();
    };
    ERR_clear_error();
    const Bio pem(BIO_new_mem_buf(certificatePem.constData(), int(certificatePem.size())));
    const Cert cert(pem ? PEM_read_bio_X509(pem.get(), nullptr, nullptr, nullptr) : nullptr);
    if (!cert)
        return failed("certificate");
    const Bio in(BIO_new_mem_buf(data.constData(), int(data.size())));
    constexpr unsigned flags = CMS_BINARY | CMS_PARTIAL | CMS_STREAM;
    const Cms cms(CMS_encrypt(nullptr, nullptr, EVP_aes_256_gcm(), flags));
    if (!in || !cms)
        return failed("message");
    CMS_RecipientInfo *to = CMS_add1_recipient_cert(cms.get(), cert.get(), CMS_KEY_PARAM);
    EVP_PKEY_CTX *key = to ? CMS_RecipientInfo_get0_pkey_ctx(to) : nullptr;
    if (!key || EVP_PKEY_CTX_set_rsa_padding(key, RSA_PKCS1_OAEP_PADDING) <= 0
        || EVP_PKEY_CTX_set_rsa_oaep_md(key, EVP_sha256()) <= 0)
        return failed("recipient");
    const Bio out(BIO_new(BIO_s_mem()));
    if (!out || CMS_final(cms.get(), in.get(), nullptr, CMS_BINARY) != 1 || PEM_write_bio_CMS(out.get(), cms.get()) != 1)
        return failed("encryption");
    char *bytes = nullptr;
    const long n = BIO_get_mem_data(out.get(), &bytes);
    return QByteArray(bytes, qsizetype(n));
}
