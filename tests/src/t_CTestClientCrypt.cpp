// The ciphers of the fake clients (fixture/CTestClientCrypt), against references independent of the server: the test
//  vectors of Blowfish and Twofish, the bytes real clients send (captured), the keys the 4.0.6 client and POL carry,
//  and POL's decryption of the streams.

#include <doctest/doctest.h>
#include "fixture/CTestClientCrypt.h"
#include <iterator>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    std::vector<byte> FromHex(std::string_view sv)
    {
        auto Digit = [](char c) noexcept {
            return (c <= '9') ? (c - '0') : (c - 'a' + 10);
        };
        std::vector<byte> v;
        for (size_t i = 0; i + 1 < sv.size(); i += 2)
            v.push_back(byte((Digit(sv[i]) << 4) | Digit(sv[i + 1])));
        return v;
    }

    std::string ToHex(const byte* pb, size_t uiLen)
    {
        constexpr char kpcDigits[] = "0123456789abcdef";
        std::string s;
        for (size_t i = 0; i < uiLen; ++i)
        {
            s += kpcDigits[pb[i] >> 4];
            s += kpcDigits[pb[i] & 0xF];
        }
        return s;
    }

    // The bytes the 1.25 clients send for these packets, with the seed 0x12345678: captured by executing their send
    //  functions under qemu-i386 (the vectors of t_CCrypto.cpp). The login stream is one connection: 0x80, 0xA0, then
    //  0x91 and 0x73 on the same masks; the game stream is a new connection: 0x91 and 0x73.
    constexpr dword kdwCapturedSeed = 0x12345678;
    constexpr std::string_view kpcLoginPlain = "80726f746174696f6e5f7465737400000000000000000000000000000000007465737470617373776f7264000000000000000000000000000000000000ff";
    constexpr std::string_view kpcSelectPlain = "a00001";
    constexpr std::string_view kpcGamePlain = "917f000001726f746174696f6e5f7465737400000000000000000000000000000000007465737470617373776f7264000000000000000000000000000000000000";
    constexpr std::string_view kpcFollowPlain = "732a";

    struct Captured
    {
        dword dwVersion;
        dword dwKey1;
        dword dwKey2;
        std::string_view svLogin;
        std::string_view svGame;
    };
    constexpr Captured kCaptured[] = {
        {1'25'34'00, 0x38ecedac, 0x025720c6,
            "52ddfe7a20121c93d645bf46a45950ee31de2952efb19e09c2a715cca0960db4c3e6f8f0673697c3f37aa6a7950c40e635dc"
            "2852ef31dea9124fe1b61d3782d72cc111f1be98f86c338440b547bcf065ab52a2ad104e61f63d58ea335f69f23f596a737f"
            "8ddf683f13964e2b1d9ccd7dca23d7ad10ce2156edb01e49e237dd28d2afe224",
            "43d0910e40141a88d96ea24cb972248b42aa2952efb19e09c2a715cca0960dc0a6958cf4633690c4fd7bb1d0fa7e24e635dc"
            "2852ef31dea9124fe1b61dc822d72d2344"},
        {1'25'35'00, 0x383477bc, 0x02345cc6,
            "52ddfe7aa052bcc37e91d5f37eb4a6958c00c6a5144c60f63d58ea335f69728bdce9ff73a656271b1f0c9dba9b8b03c7a594"
            "0c40e635dca8124fe1b61d3782d72cc111f13ed8583c9b502a009d51061e168c4d5aebb39f09c2a715cca0968d00466574fc"
            "4cbfd8e7ffe07536131b8e5c5a6bf3bf19ca2357edb01e49e237dd28d2afe224",
            "43d0910ec054bad871bac8f9639fd2f0ff74c6a5144c60f63d58ea335f6972ffb99a8b77a256201c110d8acdf4f967c7a594"
            "0c40e635dca8124fe1b61dc822d72d2344"},
        {1'25'36'00, 0x387fc5cc, 0x021510c6,
            "524e1e659b1430fb6e866065aa6000d91400d91400d91400d91400d91400d96065aa6070b86773ae7b72bd1400d91400d914"
            "00d91400d91400d91400d9eba0d91591a61400d8666fad7574b07b6e866065aa6000d91400d91400d91400d91400d91400d9"
            "6065aa6070b86773ae7b72bd1400d91400d91400d91400d91400d91400d9672a",
            "43437111fb1236e061ad7d6fb74b74bc6774d91400d91400d91400d91400d91400d91474bc6774a97573aa636fab7000d914"
            "00d91400d91400d91400d91400d91473f3"},
    };

    std::vector<byte> Encrypt(CTestLoginCipher& cipher, std::string_view svPlain)
    {
        std::vector<byte> v = FromHex(svPlain);
        cipher.Encrypt(v.data(), v.size());
        return v;
    }
}

TEST_SUITE("Fixture crypt")
{
    TEST_CASE("The keys of a client version, by the formula: as the clients and POL carry them")
    {
        struct Known
        {
            dword dwVersion;
            dword dwKey1;
            dword dwKey2;
        };
        constexpr Known kKnown[] = {
            // The 1.25 clients captured (above).
            {1'25'34'00, 0x38ECEDAC, 0x025720C6},
            {1'25'35'00, 0x383477BC, 0x02345CC6},
            {1'25'36'00, 0x387FC5CC, 0x021510C6},
            // POL's 2.0.0x (cryptkey.cpp, CalculateCryptKeys): a patch of 2.0.0, the keys of 2.0.0.
            {2'00'00'24, 0x2D13A5FD, 0xA39D527F},
            // POL's list of the clients (cryptkey.cpp, the comments).
            {3'00'01'00, 0x2DABA7ED, 0xA3C17E7F},
            {5'00'00'00, 0x2E93A5FD, 0xA25D527F},
            {6'00'14'00, 0x2C022D1D, 0xA31DA27F},
            {7'00'00'00, 0x2F93A5FD, 0xA2DD527F},
            {7'00'04'00, 0x2F7385BD, 0xA2AD127F},
            // The 4.0.6 client (gold_client.exe): the constants of its login cipher, at 0x00419890 (0x2f43ed9c in the
            //  first XOR, which shifts the low bit out).
            {4'00'06'00, 0x2F43ED9D, 0xA2B4227F},
        };
        for (const Known& known : kKnown)
        {
            CAPTURE(known.dwVersion);
            const CTestClientKeys keys = GetTestClientKeys(known.dwVersion);
            CHECK(keys.dwKey1 == known.dwKey1);
            CHECK(keys.dwKey2 == known.dwKey2);
        }
    }

    TEST_CASE("The ciphers of a client version")
    {
        CHECK(GetTestLoginCipher(1'25'00'00) == TestLoginCipher::Old);
        CHECK(GetTestLoginCipher(1'25'35'09) == TestLoginCipher::Old);       // 1.25.35i.
        CHECK(GetTestLoginCipher(1'25'36'00) == TestLoginCipher::V12536);
        CHECK(GetTestLoginCipher(1'25'37'00) == TestLoginCipher::Standard);
        CHECK(GetTestLoginCipher(7'00'45'65) == TestLoginCipher::Standard);
        CHECK(GetTestGameCipher(1'25'37'00) == TestGameCipher::Login);
        CHECK(GetTestGameCipher(1'26'00'00) == TestGameCipher::BlowfishOneTable);
        CHECK(GetTestGameCipher(1'26'00'01) == TestGameCipher::BlowfishOneTable);    // 1.26.0a.
        CHECK(GetTestGameCipher(1'26'00'02) == TestGameCipher::BlowfishLateSwitch);  // 1.26.0b.
        CHECK(GetTestGameCipher(1'26'01'00) == TestGameCipher::Blowfish);
        CHECK(GetTestGameCipher(2'00'00'00) == TestGameCipher::Blowfish);
        CHECK(GetTestGameCipher(2'00'00'02) == TestGameCipher::Blowfish);            // 2.0.0b.
        CHECK(GetTestGameCipher(2'00'00'03) == TestGameCipher::BlowfishTwofish);     // 2.0.0c.
        CHECK(GetTestGameCipher(2'00'00'24) == TestGameCipher::BlowfishTwofish);     // 2.0.0x.
        CHECK(GetTestGameCipher(2'00'03'02) == TestGameCipher::BlowfishTwofish);     // 2.0.3b.
        CHECK(GetTestGameCipher(2'00'04'00) == TestGameCipher::Twofish);
    }

    TEST_CASE("Blowfish: the test vectors of the cipher")
    {
        // Eric Young's vectors (the key, the block, the encrypted block), on Schneier's page of Blowfish.
        struct Vector
        {
            std::string_view svKey;
            dword dwLeft, dwRight;
            dword dwCipherLeft, dwCipherRight;
        };
        constexpr Vector kVectors[] = {
            {"0000000000000000", 0x00000000, 0x00000000, 0x4EF99745, 0x6198DD78},
            {"ffffffffffffffff", 0xFFFFFFFF, 0xFFFFFFFF, 0x51866FD5, 0xB85ECB8A},
            {"0123456789abcdef", 0x11111111, 0x11111111, 0x61F9C380, 0x2281B096},
        };
        for (const Vector& vector : kVectors)
        {
            CAPTURE(vector.svKey);
            const std::vector<byte> vKey = FromHex(vector.svKey);
            CTestBlowfish cipher;
            cipher.SetKey(vKey.data(), vKey.size());
            dword dwLeft = vector.dwLeft, dwRight = vector.dwRight;
            cipher.EncryptBlock(dwLeft, dwRight);
            CHECK(dwLeft == vector.dwCipherLeft);
            CHECK(dwRight == vector.dwCipherRight);
        }
    }

    TEST_CASE("Twofish: the test vectors of the cipher, for a key of 128 bits")
    {
        // The paper's ecb_tbl.txt, for 128 bits: from the zero key and block, each key the block before, each block the
        //  last ciphertext.
        constexpr std::string_view kpcChain[] = {
            "00000000000000000000000000000000",
            "00000000000000000000000000000000",
            "9f589f5cf6122c32b6bfec2f2ae8c35a",
            "d491db16e7b1c39e86cb086b789f5419",
            "019f9809de1711858faac3a3ba20fbc3",
        };
        for (size_t i = 2; i < std::size(kpcChain); ++i)
        {
            CAPTURE(i);
            const std::vector<byte> vKey = FromHex(kpcChain[i - 2]);
            std::vector<byte> vBlock = FromHex(kpcChain[i - 1]);
            CTestTwofish cipher;
            cipher.SetKey(vKey.data());
            cipher.EncryptBlock(vBlock.data());
            CHECK(ToHex(vBlock.data(), vBlock.size()) == kpcChain[i]);
        }
    }

    TEST_CASE("The login cipher: the bytes the 1.25 clients send, captured")
    {
        for (const Captured& captured : kCaptured)
        {
            CAPTURE(captured.dwVersion);
            const CTestClientKeys keys = GetTestClientKeys(captured.dwVersion);
            CHECK(keys.dwKey1 == captured.dwKey1);
            CHECK(keys.dwKey2 == captured.dwKey2);

            // The login connection: the same masks from the login to the game login.
            CTestLoginCipher login(captured.dwVersion, kdwCapturedSeed);
            std::vector<byte> vStream = Encrypt(login, kpcLoginPlain);
            for (const std::string_view sv : {kpcSelectPlain, kpcGamePlain, kpcFollowPlain})
            {
                const std::vector<byte> v = Encrypt(login, sv);
                vStream.insert(vStream.end(), v.begin(), v.end());
            }
            CHECK(ToHex(vStream.data(), vStream.size()) == captured.svLogin);

            // A game connection: the login cipher from its seed (TestGameCipher::Login).
            REQUIRE(GetTestGameCipher(captured.dwVersion) == TestGameCipher::Login);
            CTestClientCipher game(captured.dwVersion, kdwCapturedSeed, true);
            std::vector<byte> vGame = FromHex(std::string(kpcGamePlain) + std::string(kpcFollowPlain));
            game.Encrypt(vGame.data(), vGame.size());
            CHECK(ToHex(vGame.data(), vGame.size()) == captured.svGame);
        }
    }

    TEST_CASE("The login cipher from 1.25.37: the bytes POL's decryption reads")
    {
        // The 4.0.6 client (0x00419890): the high mask shifts twice, with the first key each time. These bytes, from the
        //  seed 0x12345678, are those POL's LoginCrypt::Decrypt reads back as the packet.
        CTestLoginCipher login(4'00'06'00, kdwCapturedSeed);
        const std::vector<byte> v = Encrypt(login, kpcLoginPlain);
        CHECK(ToHex(v.data(), v.size()) ==
            "52641b313c253ebbfb6a1128aa6776445d51d79435654d59d316f485bda1af5c8e798e721fb36c87e84e054fd893b6a42de98bbaa2"
            "aea82b6aca9ab22613");
    }

    TEST_CASE("The game ciphers of the clients: the streams POL's decryption reads")
    {
        // The bytes a client sends for zeros, with the seed 0x7F000001: POL's BlowFish, TwoFish, and both, read them back
        //  as zeros. Blowfish after the trigger takes the next table; Twofish encrypts its table again each 256 bytes.
        constexpr dword kdwSeed = 0x7F000001;
        SUBCASE("Blowfish, 1.26.1 to 2.0.0b")
        {
            std::vector<byte> v(21052, 0);
            CTestClientCipher cipher(1'26'04'00, kdwSeed, true);
            cipher.Encrypt(v.data(), 100);      // In parts, as the packets: the stream doesn't depend on them.
            cipher.Encrypt(v.data() + 100, v.size() - 100);
            CHECK(ToHex(v.data(), 16) == "04350551e8412cee411588f4b3f3736b");
            CHECK(ToHex(v.data() + 21036, 16) == "87725038aceba8966a75d0b11257764f");
        }
        SUBCASE("Twofish, from 2.0.4")
        {
            std::vector<byte> v(272, 0);
            CTestClientCipher cipher(7'00'45'65, kdwSeed, true);
            cipher.Encrypt(v.data(), 3);
            cipher.Encrypt(v.data() + 3, v.size() - 3);
            CHECK(ToHex(v.data(), 16) == "b31dd95046c764887de83057ed456ffc");
            CHECK(ToHex(v.data() + 256, 16) == "503b426cc5430ea3f316950c01c634ae");
        }
        SUBCASE("Blowfish then Twofish, 2.0.0c to 2.0.3")
        {
            std::vector<byte> v(16, 0);
            CTestClientCipher cipher(2'00'01'00, kdwSeed, true);
            cipher.Encrypt(v.data(), v.size());
            CHECK(ToHex(v.data(), v.size()) == "b728dc01ae8648663cfdb8a35eb61c97");
        }
    }

    TEST_CASE("The Blowfish of the first 1.26 clients, from their code")
    {
        // The keystream from the tables of client_1.26.0.exe (the keys at 0x004e0418, the seeds at 0x004e04b0 and
        //  0x004e0640, 16 bytes apart: the first 8 of each are the seed), by the Blowfish of a library in 64-bit CFB
        //  (Python's cryptography): the bytes the client sends for zeros.
        constexpr dword kdwSeed = 0x7F000001;
        SUBCASE("1.26.0 and 1.26.0a: the first key, never another")
        {
            // 0x004b00d9 builds the object of the connection with the table 0; the send (0x004affe0) never takes
            //  another. 1.26.0a does the same.
            for (const dword dwVersion : {1'26'00'00u, 1'26'00'01u})
            {
                CAPTURE(dwVersion);
                std::vector<byte> v(21052, 0);
                CTestClientCipher cipher(dwVersion, kdwSeed, true);
                cipher.Encrypt(v.data(), 100);
                cipher.Encrypt(v.data() + 100, v.size() - 100);
                CHECK(ToHex(v.data(), 16) == "cafd51656f231f05060b60c49538e6b1");
                CHECK(ToHex(v.data() + 21036, 16) == "871cf9214e98478ae9342cc4d20ec07d");     // The same key.
            }
        }
        SUBCASE("1.26.0b: the next key after the send that reaches the trigger, from the first seeds")
        {
            // 0x004b0ac0, after send(): the bytes sent are counted; from 0x522C the count goes back to 0 and
            //  0x0040e6b0(1, (table + 3) % 11) takes the next key with the seed of the first set (1.26.1 takes the
            //  second, in the middle of a send). The bytes of the send that passes the trigger keep the old key.
            std::vector<byte> v(21016, 0);
            CTestClientCipher cipher(1'26'00'02, kdwSeed, true);
            cipher.Encrypt(v.data(), 21000);
            cipher.Encrypt(v.data() + 21000, 16);   // Still below the trigger: the same key.
            CHECK(ToHex(v.data(), 16) == "04350551e8412cee411588f4b3f3736b");
            CHECK(ToHex(v.data() + 21000, 16) == "9ede0383e4fca1ae7394499f9e60e955");

            std::vector<byte> vPassing(36, 0);      // 21052 bytes sent in all: past the trigger, in this send.
            cipher.Encrypt(vPassing.data(), vPassing.size());
            std::vector<byte> vNext(16, 0);
            cipher.Encrypt(vNext.data(), vNext.size());
            CHECK(ToHex(vPassing.data() + 20, 16) == "618eaadb33f4c009e1061382a8c2c86d");    // 21036: the old key.
            CHECK(ToHex(vNext.data(), 16) == "9f95b798bec0d908ba4011f92fbe937c");    // The table 4, the first seed.
        }
    }
}
