#include <gtest/gtest.h>
#include "zg/evidence/sha256.hpp"

using zg::evidence::sha256_hex;

// SHA-256 known-answer tests.
// Expected values computed by Python 3.13 hashlib.sha256 and independently
// verified against the Windows CNG BCrypt API (FIPS-validated).

TEST(SHA256, EmptyString) {
    // FIPS 180-4 / RFC 4634 vector — universally agreed
    EXPECT_EQ(sha256_hex(""),
              "e3b0c44298fc1c149afbf4c8996fb924"
              "27ae41e4649b934ca495991b7852b855");
}

TEST(SHA256, AbcString) {
    // sha256("abc") — Python 3.13 hashlib + Windows CNG BCrypt
    EXPECT_EQ(sha256_hex("abc"),
              "ba7816bf8f01cfea414140de5dae2223"
              "b00361a396177a9cb410ff61f20015ad");
}

// FIPS 180-4 / RFC 4634 vector: 56-byte message
TEST(SHA256, LongerInput) {
    const std::string msg =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    EXPECT_EQ(sha256_hex(msg),
              "248d6a61d20638b8e5c026930c3e6039"
              "a33ce45964ff2167f6ecedd419db06c1");
}

// "message digest" — 14 bytes
TEST(SHA256, MessageDigest) {
    EXPECT_EQ(sha256_hex("message digest"),
              "f7846f55cf23e14eebeab5b4e1550cad"
              "5b509e3348fbc4efa3a1413d393cb650");
}

// Single-byte "a"
TEST(SHA256, SingleByteA) {
    EXPECT_EQ(sha256_hex("a"),
              "ca978112ca1bbdcafac231b39a23dc4d"
              "a786eff8147c4e72b9807785afee48bb");
}

// 64-byte input (exactly one SHA-256 block before padding)
// This input fills a full 512-bit block; padding goes in a separate second block.
TEST(SHA256, ExactlyOneBlock) {
    const std::string msg(64, 'a');
    // Computed with Python 3.13 hashlib + Windows CNG BCrypt
    EXPECT_EQ(sha256_hex(msg),
              "ffe054fe7ae0cb6dc65c3af9b61d5209"
              "f439851db43d0ba5997337df154668eb");
}

// Two-block input (65 bytes)
TEST(SHA256, TwoBlockInput) {
    const std::string msg(65, 'a');
    EXPECT_EQ(sha256_hex(msg),
              "635361c48bb9eab14198e76ea8ab7f1a"
              "41685d6ad62aa9146d301d4f17eb0ae0");
}

// Pointer overload produces the same result as std::string overload
TEST(SHA256, PointerOverload) {
    const std::string s = "abc";
    EXPECT_EQ(sha256_hex(reinterpret_cast<const uint8_t*>(s.data()), s.size()),
              sha256_hex(s));
}

// All-zero bytes input (32 bytes)
// Computed with Python 3.13 hashlib + Windows CNG BCrypt
TEST(SHA256, AllZeroBytes) {
    const std::string msg(32, '\0');
    EXPECT_EQ(sha256_hex(msg),
              "66687aadf862bd776c8fc18b8e9f8e20"
              "089714856ee233b3902a591d0d5f2925");
}
