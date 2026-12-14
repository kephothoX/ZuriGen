#pragma once
#include <string>
#include <array>
#include <cstdint>

namespace zg::evidence {

// Pure C++ SHA-256 implementation (no OpenSSL required)
// Conforms to FIPS 180-4.
// Returns lowercase hex string of 64 characters.
[[nodiscard]] std::string sha256_hex(const std::string& data);
[[nodiscard]] std::string sha256_hex(const uint8_t* data, size_t len);

}  // namespace zg::evidence
