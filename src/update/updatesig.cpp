#include "updatesig.h"

#include <openssl/evp.h>

#include <array>
#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

namespace kmupdate {

std::string_view publicKey()
{
#ifdef KMESSAGING_UPDATE_PUBKEY
    return KMESSAGING_UPDATE_PUBKEY;
#else
    return {};
#endif
}

namespace {

std::string_view trimmed(std::string_view s)
{
    const auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && ws(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && ws(s.back()))
        s.remove_suffix(1);
    return s;
}

// exactly `size` bytes from base64, else empty
std::vector<unsigned char> fromBase64(std::string_view b64, size_t size)
{
    b64 = trimmed(b64);
    if (b64.empty() || b64.size() % 4 != 0 || b64.size() > 4 * ((size + 2) / 3))
        return {};
    std::vector<unsigned char> out(b64.size() / 4 * 3 + 1);
    const int n = EVP_DecodeBlock(out.data(), reinterpret_cast<const unsigned char *>(b64.data()), int(b64.size()));
    if (n < 0)
        return {};
    // (EVP_DecodeBlock counts the padding as bytes)
    size_t len = size_t(n);
    if (b64.back() == '=')
        --len;
    if (b64.size() > 1 && b64[b64.size() - 2] == '=')
        --len;
    if (len != size)
        return {};
    out.resize(size);
    return out;
}

} // namespace

std::string sha256File(const std::filesystem::path &file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return {};
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!ctx || EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1)
        return {};
    std::vector<char> buf(1 << 20);
    while (in) {
        in.read(buf.data(), std::streamsize(buf.size()));
        const auto got = in.gcount();
        if (got > 0 && EVP_DigestUpdate(ctx.get(), buf.data(), size_t(got)) != 1)
            return {};
    }
    if (in.bad())
        return {};
    std::array<unsigned char, 32> md{};
    unsigned int mdLen = 0;
    if (EVP_DigestFinal_ex(ctx.get(), md.data(), &mdLen) != 1 || mdLen != md.size())
        return {};
    static const char hex[] = "0123456789abcdef";
    std::string s;
    for (unsigned char c : md) {
        s += hex[c >> 4];
        s += hex[c & 15];
    }
    return s;
}

std::string signedText(std::string_view fileName, std::string_view sha256Hex)
{
    std::string t = "kmessaging-update-v1\n";
    t += fileName;
    t += '\n';
    t += sha256Hex;
    t += '\n';
    return t;
}

bool verify(std::string_view fileName, std::string_view sha256Hex, std::string_view sigBase64)
{
    const auto key = fromBase64(publicKey(), 32);
    const auto sig = fromBase64(sigBase64, 64);
    if (key.empty() || sig.empty() || sha256Hex.size() != 64 || fileName.empty()
        || fileName.find_first_of("\n\r/\\") != std::string_view::npos)
        return false;
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pkey(
        EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, key.data(), key.size()), EVP_PKEY_free);
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!pkey || !ctx || EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, pkey.get()) != 1)
        return false;
    const std::string text = signedText(fileName, sha256Hex);
    return EVP_DigestVerify(ctx.get(), sig.data(), sig.size(), reinterpret_cast<const unsigned char *>(text.data()),
                            text.size())
        == 1;
}

namespace {
bool parseVersion(std::string_view s, std::vector<unsigned long> &out)
{
    out.clear();
    unsigned long n = 0;
    bool digit = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') {
            n = n * 10 + unsigned(c - '0');
            if (n > 1000000)
                return false;
            digit = true;
        } else if (c == '.' && digit) {
            out.push_back(n);
            n = 0;
            digit = false;
        } else {
            return false;
        }
    }
    if (!digit)
        return false;
    out.push_back(n);
    return true;
}
} // namespace

bool newerVersion(std::string_view candidate, std::string_view current)
{
    std::vector<unsigned long> a, b;
    if (!parseVersion(candidate, a) || !parseVersion(current, b))
        return false;
    while (a.size() < b.size())
        a.push_back(0);
    while (b.size() < a.size())
        b.push_back(0);
    return a > b;
}

} // namespace kmupdate
