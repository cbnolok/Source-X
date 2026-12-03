// The login of the fake clients that encrypt as their version (CTestClientCipher): the server finds the version by the
//  keys of the shipped table (src/sphereCrypt.ini), for each cipher of the clients, then decrypts what follows on both
//  connections.

#include <doctest/doctest.h>
#include "fixture/CFakeClient.h"
#include "fixture/CTestEngine.h"
#include "fixture/CTestScopes.h"
#include "CWorldTestAccess.h"
#include "../../src/game/chars/CChar.h"
#include "../../src/game/clients/CAccount.h"
#include "../../src/game/clients/CClient.h"
#include "../../src/network/send.h"
#include <ostream>
#include <string>
#include <vector>

namespace
{
    // A version of each cipher (CTestClientCrypt.h), at its ends. Not 1.26.0 and 1.26.0a: their Blowfish keeps the
    //  first key, the server takes the second one. Not the clients before 1.26.4i: the server sends them 0xBC of 3
    //  bytes, they read 2.
    constexpr dword kdwEncryptedVersions[] = {
        1'26'04'09,     // 1.26.4i: Blowfish; of the keys of 1.26.4, the last without the version request (0xBD).
        2'00'00'02,     // 2.0.0b: Blowfish, the last.
        2'00'00'03,     // 2.0.0c: Blowfish then Twofish, the first.
        2'00'03'02,     // 2.0.3b: Blowfish then Twofish, the last.
        2'00'04'00,     // Twofish, the first.
        3'00'08'17,     // 3.0.8q: the last that reads the address of 0xA8 in the order of the packet.
        3'00'08'19,     // 3.0.8s: the first that reads it reversed.
        4'00'06'00,     // Twofish: the 4.0.6 client of the addresses cited by the fixture (gold_client.exe).
        CFakeClient::kdwDefaultVersion,     // Twofish, 7.0.45.65.
    };
    // The 1.25 clients, each login cipher: on the game connection too, from its seed.
    constexpr dword kdw125Versions[] = {
        1'25'35'00,     // The old login cipher (to 1.25.35).
        1'25'36'00,     // Its own.
        1'25'37'00,     // The standard one, of the later clients.
    };
    // The clients that keep their connection for the game server when it has the address of the login server, checked
    //  (CFakeClient::Unconnected::fSameAddress).
    constexpr dword kdwSameAddressVersions[] = {
        1'26'00'02,     // 1.26.0b.
    };
    // The server doesn't send the version request to the clients of keys to 1.26.4 (CClientLog.cpp).
    constexpr dword kdwLastWithoutVersion = 1'26'04'00;
    // The order of the address in 0xA8: the clients read it reversed from 3.0.8s (CFakeClient.cpp). The login server
    //  doesn't know the version of the client when it sends it (no version request yet, nor 0xEF before 6.0.5): it
    //  writes it in the order of the clients from 4.0.0 (MAXCLIVER_REVERSEIP) for any.
    constexpr dword kdwReversedServerIP = 3'00'08'19;
    constexpr dword kdwSeedWithVersion = 6'00'05'00;    // 0xEF reports the version (CFakeClient::ConnectLogin).

    std::string Join(const std::vector<std::string>& vLines)
    {
        std::string s;
        for (const std::string& sLine : vLines)
            s += sLine + "\n";
        return s;
    }

    CRectMap WholeMap()
    {
        return CRectMap(0, 0, CTestEngine::kiMapSize, CTestEngine::kiMapSize, 0);
    }
}

TEST_SUITE("Fixture encrypted login")
{
    TEST_CASE("The login of an encrypted client, for each cipher: its version from its keys, then its char walks")
    {
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestRegionScope region(WholeMap());
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN})
            CTestEngine::CharDef(id);
        const dword uiObjs = CObjBase::sm_iCount;

        for (const dword dwVersion : kdwEncryptedVersions)
        {
            CAPTURE(dwVersion);
            {
                CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
                // The server takes the encrypted clients only (UseNoCrypt=0, the default): it found the keys. The
                //  version of the keys (without the patch: the keys don't change with it) goes with the account to the
                //  game server.
                const dword dwKeys = (dwVersion / 100) * 100;
                REQUIRE(client.ConnectLogin());
                CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == dwKeys);
                // The version request (0xBD), to a client of keys after 1.26.4 that didn't report its version with the
                //  seed.
                const bool fRequested = (dwKeys > kdwLastWithoutVersion) && (dwVersion < kdwSeedWithVersion);
                CHECK(client.WasVersionRequested() == fRequested);
                REQUIRE(!client.GetServerList().empty());
                if (dwVersion >= kdwReversedServerIP)
                {
                    // The address of the server, as the client reads it.
                    const byte* pbIP = client.GetServerList().front().abIP;
                    CHECK(pbIP[0] == 127);
                    CHECK(pbIP[1] == 0);
                    CHECK(pbIP[2] == 0);
                    CHECK(pbIP[3] == 1);
                }
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                CHECK(client.GetRelay().abIP[0] == 127);
                CHECK(client.GetRelay().abIP[3] == 1);

                // The game connection: the cipher of the version, found from the key of the relay.
                REQUIRE(client.ConnectGame());
                if (dwKeys > kdwLastWithoutVersion)
                    CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
                else
                    CHECK(client.GetNetState()->getCryptVersion() == dwKeys);

                CFakeClient::CharCreation creation;
                creation.bStartLoc = byte(start.GetIndex());
                CChar* pChar = client.CreateChar(creation);
                REQUIRE(pChar != nullptr);
                CHECK(pChar->GetTopPoint() == pt);
                CHECK(pChar->GetClientActive() == client.GetClient());

                // The server decrypts the stream as it goes on: the steps.
                CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                CHECK(pChar->GetTopPoint().m_x == pt.m_x + 2);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The sends of an encrypted client merged in one read: the server decrypts them as one stream")
    {
        // The network joins the sends (CFakeClient::ReceiveMerged). The ciphers of these clients go on byte after byte,
        //  wherever a send ends (the Blowfish ones take the next key at 21036 bytes from the start of the stream): the
        //  server decrypts the reads as the client encrypted the sends. The client sends pings (0x73, of 2 bytes) past
        //  those bytes, by reads of 10 sends.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestStartLocScope start("fixture area", "fixture inn", CTestEngine::Point(150, 150));

        constexpr size_t kuiReads = 11;
        constexpr size_t kuiSendsEach = 10;
        constexpr size_t kuiPingsEach = 100;    // 11 reads of 2000 bytes: 22000.
        for (const dword dwVersion : kdwEncryptedVersions)
        {
            CAPTURE(dwVersion);
            CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
            REQUIRE(client.ConnectLogin());
            REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
            REQUIRE(client.ConnectGame());

            const size_t uiAnswers = client.CountSent(0x73);
            size_t uiPings = 0;
            for (size_t uiRead = 0; uiRead < kuiReads; ++uiRead)
            {
                std::vector<std::vector<byte>> vSends(kuiSendsEach);
                for (std::vector<byte>& vSend : vSends)
                {
                    for (size_t i = 0; i < kuiPingsEach; ++i, ++uiPings)
                    {
                        vSend.push_back(0x73);
                        vSend.push_back(byte(uiPings));
                    }
                }
                client.ReceiveMerged(vSends);
                REQUIRE(client.CountSent(0x73) == uiAnswers + uiPings);
            }
            // The answers, in the order of the pings.
            size_t uiAnswer = 0, uiWrong = 0;
            for (const std::vector<byte>& vPacket : client.GetSent())
            {
                if ((vPacket.size() < 2) || (vPacket[0] != 0x73))
                    continue;
                if ((uiAnswer >= uiAnswers) && (vPacket[1] != byte(uiAnswer - uiAnswers)))
                    ++uiWrong;
                ++uiAnswer;
            }
            CHECK(uiWrong == 0);
            CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
        }
    }

    TEST_CASE("The login of an encrypted 1.25 client: the login cipher on both connections, to the char list")
    {
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestStartLocScope start("fixture area", "fixture inn", CTestEngine::Point(150, 150));

        for (const dword dwVersion : kdw125Versions)
        {
            CAPTURE(dwVersion);
            CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
            REQUIRE(client.ConnectLogin());
            CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == dwVersion);
            CHECK(!client.WasVersionRequested());
            REQUIRE(!client.GetServerList().empty());
            REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
            REQUIRE(client.ConnectGame());
            CHECK(client.GetNetState()->getCryptVersion() == dwVersion);
            REQUIRE(client.GetCharList().vStarts.size() > start.GetIndex());
            CHECK(client.GetCharList().vStarts[start.GetIndex()].sName == "fixture inn");
            CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
        }
    }

    TEST_CASE("The relay of an encrypted client to the address of the login server: 0x91 on the same connection")
    {
        // The client keeps its connection, and sends 0x91 alone, with the game cipher: the server decrypts it as the
        //  first packet after the relay (CCrypto::RelayGameCryptStart).
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestStartLocScope start("fixture area", "fixture inn", CTestEngine::Point(150, 150));

        for (const dword dwVersion : kdwSameAddressVersions)
        {
            CAPTURE(dwVersion);
            CFakeClient client(dwVersion, CFakeClient::Unconnected{true, true});
            REQUIRE(client.ConnectLogin());
            REQUIRE(!client.GetServerList().empty());
            REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
            REQUIRE(client.ConnectGame());
            REQUIRE(client.GetCharList().vStarts.size() > start.GetIndex());
            CHECK(client.GetCharList().vStarts[start.GetIndex()].sName == "fixture inn");
            CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
        }
    }

    TEST_CASE("The login of an encrypted client: the server without its keys refuses it as unencrypted")
    {
        CTestRunModeScope run;
        // The tests don't load the ini files: the server knows no keys, the client is taken for an unencrypted one,
        //  refused (UseNoCrypt=0: PacketLoginError::EncNoCrypt, sent as Other).
        CFakeClient client(CFakeClient::kdwDefaultVersion, CFakeClient::Unconnected{true});
        CHECK(!client.ConnectLogin());
        CHECK(client.GetLoginError() == PacketLoginError::Other);
    }
}
