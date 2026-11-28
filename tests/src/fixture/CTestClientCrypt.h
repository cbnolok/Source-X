#ifndef _INC_CTESTCLIENTCRYPT_H
#define _INC_CTESTCLIENTCRYPT_H

#include "../../../src/common/common.h"
#include <array>
#include <cstddef>
#include <optional>

// The encryption of the bytes a real client sends, for the fake clients. Written from references independent of the
//  server: the papers of Blowfish and Twofish (checked by their test vectors), POL (pol-core/pol/crypt) and ClassicUO
//  (Network/Encryption) for the modes and the keys of the clients, the decompiled 4.0.6 client (gold_client.exe), the
//  code of the older clients (client_<version>.exe: the addresses cited are in those files), and the bytes the 1.25
//  clients send, captured from them. Never from the server's CCrypto: the cipher is part of the protocol, CCrypto is
//  what the tests check.
// The server's packets aren't encrypted for the fake clients: they read them before the network output (the stream a
//  Twofish client decrypts, by its MD5, isn't needed).

// The versions are numbers in the format of the server (major * 1000000 + minor * 10000 + revision * 100 + patch).

// The keys of a version, from its major, minor and revision (the patch doesn't change them): the formula of POL
//  (cryptkey.cpp, CalculateCryptKeys) and ClassicUO (EncryptionHelper.CalculateKeys), the same one. The first key is
//  the one of the high mask of the login cipher.
struct CTestClientKeys
{
    dword dwKey1;
    dword dwKey2;
};
CTestClientKeys GetTestClientKeys(dword dwVersion) noexcept;

// The login cipher of a version: the two masks from the seed, a byte of the low one on each byte sent, then a step.
enum class TestLoginCipher : byte
{
    Old,        // To 1.25.35: each mask shifts with a bit of the other, and its key (POL's LoginCrypt::Decrypt_Old).
    V12536,     // 1.25.36: by multiplications (POL's Decrypt_1_25_36).
    Standard,   // From 1.25.37: the high mask shifts twice (POL's Decrypt; the 4.0.6 client at 0x00419890).
};
TestLoginCipher GetTestLoginCipher(dword dwVersion) noexcept;

// The cipher of a version on the game connection.
enum class TestGameCipher : byte
{
    Login,              // Before 1.26.0: the login cipher, from the seed of the game connection (the 1.25 clients:
                        //  the captures of t_CCrypto.cpp, and 1.25.37 at 0x004711c0; POL and ClassicUO say Blowfish,
                        //  wrongly for them).
    BlowfishOneTable,   // 1.26.0 and 1.26.0a: Blowfish from the first key, the only one (1.26.0: the object built at
                        //  0x004b00d9 takes the table 0, and the send of 0x004affe0 never changes it).
    BlowfishLateSwitch, // 1.26.0b: from the second key; the next one after the send that reaches the trigger, with the
                        //  seed of the start (0x004b0ac0: after the bytes sent, 0x0040e6b0 with the first seeds).
    Blowfish,           // 1.26.1 to 2.0.0b: the next key at the trigger, in the middle of a send, with the seeds of
                        //  the second set (1.26.4 at 0x004b6460, 2.0.0 at 0x004bb730; POL and ClassicUO).
    BlowfishTwofish,    // 2.0.0c to 2.0.3: Blowfish as before, then Twofish on its bytes (2.0.0c at 0x004bd530, 2.0.3b
                        //  at 0x004c33b0).
    Twofish,            // From 2.0.4 (0x00426570 in that one).
};
TestGameCipher GetTestGameCipher(dword dwVersion) noexcept;

class CTestLoginCipher
{
    TestLoginCipher _cipher;
    CTestClientKeys _keys;
    dword _dwMaskLo;
    dword _dwMaskHi;

public:
    // The seed as a number (its 4 bytes are big endian on the wire).
    CTestLoginCipher(dword dwVersion, dword dwSeed) noexcept;
    void Encrypt(byte* pbData, size_t uiLen) noexcept;
};

// Blowfish (Schneier, 1993): the block cipher, the key of up to 56 bytes.
class CTestBlowfish
{
    std::array<dword, 18> _adwP;
    std::array<dword, 1024> _adwS;

    dword F(dword dw) const noexcept;

public:
    CTestBlowfish() noexcept;
    void SetKey(const byte* pbKey, size_t uiLen) noexcept;
    // The two halves of a block, as big endian words (the byte order of the test vectors).
    void EncryptBlock(dword& dwLeft, dword& dwRight) const noexcept;
};

// The Blowfish of the clients (POL's BlowFish, ClassicUO's BlowfishEncryption): 64-bit CFB, the keystream from a
//  seed of 8 bytes. The keys and seeds are tables of the client: after 21036 bytes the client takes another key, and
//  starts again from its seed, as its version does (TestGameCipher). A call of Encrypt is a send: the bytes of a
//  packet, as the fake clients send them (a real client sends what it has encrypted when it empties its buffer, so the
//  key of 1.26.0b changes at a point of the stream that depends on its sends).
class CTestBlowfishStream
{
    CTestBlowfish _cipher;
    std::array<byte, 8> _abSeed;
    TestGameCipher _mode;
    size_t _uiTable;
    size_t _uiBlockPos;
    size_t _uiStreamPos;

    void SetTable(size_t uiTable, const byte* pbSeed) noexcept;
    void NextTable(size_t uiSeedSet) noexcept;

public:
    explicit CTestBlowfishStream(TestGameCipher mode) noexcept;     // One of Blowfish.
    void Encrypt(byte* pbData, size_t uiLen) noexcept;
};

// Twofish (Schneier et al., 1998), for a key of 128 bits.
class CTestTwofish
{
    std::array<dword, 40> _adwK;    // The round subkeys.
    dword _dwS0;                    // The key of the S-boxes.
    dword _dwS1;

    dword G(dword dw) const noexcept;

public:
    CTestTwofish() noexcept;
    void SetKey(const byte* pbKey) noexcept;       // 16 bytes.
    void EncryptBlock(byte* pbBlock) const noexcept;    // 16 bytes, in place.
};

// The Twofish of the clients (POL's TwoFish; the 4.0.6 client at 0x00431620 and 0x004316b0): the key is the 4 bytes
//  of the seed on the wire, 4 times; the keystream is the 256 bytes 0 to 255 encrypted by blocks, encrypted again each
//  256 bytes.
class CTestTwofishStream
{
    CTestTwofish _cipher;
    std::array<byte, 256> _abTable;
    size_t _uiPos;

    void Refill() noexcept;

public:
    explicit CTestTwofishStream(dword dwSeed) noexcept;
    void Encrypt(byte* pbData, size_t uiLen) noexcept;
};

// What a client of the version encrypts on a connection, after the seed: on the login server the login cipher, on the
//  game server the game cipher, from the seed of each.
class CTestClientCipher
{
    std::optional<CTestLoginCipher> _login;
    std::optional<CTestBlowfishStream> _blowfish;
    std::optional<CTestTwofishStream> _twofish;

public:
    CTestClientCipher(dword dwVersion, dword dwSeed, bool fGame);
    void Encrypt(byte* pbData, size_t uiLen) noexcept;
};

#endif // _INC_CTESTCLIENTCRYPT_H
