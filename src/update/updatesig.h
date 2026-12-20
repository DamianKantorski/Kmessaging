#pragma once

// The signature on an update (Windows installer, AppImage): Ed25519 over a
// short text that names the file and its SHA-256, so a signed file can't be
// passed off under another name (an older version as a newer one, the dev
// flavour as the stable one):
//
//   kmessaging-update-v1\n<file name>\n<sha256, lower-case hex>\n
//
// The .sig beside the file on the release holds the 64-byte signature in
// base64. release.sh signs (openssl pkeyutl); the public key is built in
// (packaging/update-pubkey.txt). Plain C++ and OpenSSL: the Windows update
// service (no Qt) checks with the same code as the app.

#include <filesystem>
#include <string>
#include <string_view>

namespace kmupdate {

// the built-in public key (base64 of 32 bytes), empty when built without one
std::string_view publicKey();

// lower-case hex SHA-256 of the file; empty when it can't be read
std::string sha256File(const std::filesystem::path &file);

std::string signedText(std::string_view fileName, std::string_view sha256Hex);

// sigBase64: the .sig's content (whitespace around it ignored). True only for
// a good signature by the built-in key.
bool verify(std::string_view fileName, std::string_view sha256Hex, std::string_view sigBase64);

// "1.2.3" > "1.2.0"; numbers dot-separated, anything else makes it false
bool newerVersion(std::string_view candidate, std::string_view current);

} // namespace kmupdate
