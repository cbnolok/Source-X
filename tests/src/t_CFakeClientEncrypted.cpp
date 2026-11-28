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
#include <utility>
#include <vector>

namespace
{
    // A version of each cipher (CTestClientCrypt.h), at its ends.
    constexpr dword kdwEncryptedVersions[] = {
        1'26'00'00,     // Blowfish, the first.
        1'26'04'00,     // Blowfish; the last client without the version request (0xBD).
        2'00'00'00,     // Blowfish, the last.
        2'00'01'00,     // Blowfish then Twofish.
        2'00'04'00,     // Twofish, the first.
        4'00'06'00,     // Twofish: the 4.0.6 client of the addresses cited by the fixture (gold_client.exe).
        CFakeClient::kdwDefaultVersion,     // Twofish, 7.0.45.65.
    };
    // The 1.25 clients, each login cipher: on the game connection too, from its seed.
    constexpr dword kdw125Versions[] = {
        1'25'35'00,     // The old login cipher (to 1.25.35).
        1'25'36'00,     // Its own.
        1'25'37'00,     // The standard one, of the later clients.
    };
    constexpr dword kdwLastWithoutVersion = 1'26'04'00;
    constexpr dword kdwSeedWithVersion = 6'00'05'00;    // 0xEF reports the version (CFakeClient::ConnectLogin).
    // The season (0xBC), of 3 bytes from 1.26.4i (by its table at 0x0050e6e0); the clients from 1.26.0 to 1.26.4b
    //  read it of 2 bytes (1.26.4b at 0x0050a388), the season alone, and their handler ignores it (client_1.26.0.exe
    //  at 0x00411c50, 1.26.4 at 0x00401e80).
    constexpr dword kdwSeasonSound = 1'26'04'09;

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

    // The first server of the list (0xA8) is 127.0.0.1 for the client.
    void CheckServerIP(const CFakeClient& client)
    {
        REQUIRE(!client.GetServerList().empty());
        const byte* pbIP = client.GetServerList().front().abIP;
        CHECK(pbIP[0] == 127);
        CHECK(pbIP[1] == 0);
        CHECK(pbIP[2] == 0);
        CHECK(pbIP[3] == 1);
    }

    // A char of the client at pt, its 3 steps east (the first one turns it).
    void CreateAndWalk(CFakeClient& client, const CTestStartLocScope& start, const CPointMap& pt)
    {
        CFakeClient::CharCreation creation;
        creation.bStartLoc = byte(start.GetIndex());
        CChar* pChar = client.CreateChar(creation);
        REQUIRE(pChar != nullptr);
        CHECK(pChar->GetTopPoint() == pt);
        CHECK(pChar->GetClientActive() == client.GetClient());

        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(pChar->GetTopPoint().m_x == pt.m_x + 2);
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
                REQUIRE(client.ConnectLogin());
                CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == (dwVersion / 100) * 100);
                // The version request (0xBD), to a client that knows it and didn't report its version with the seed.
                const bool fRequested = (dwVersion > kdwLastWithoutVersion) && (dwVersion < kdwSeedWithVersion);
                CHECK(client.WasVersionRequested() == fRequested);
                // The address of the server, as the client reads it (in the order of its version: the server knows
                //  it from the keys).
                REQUIRE(!client.GetServerList().empty());
                CheckServerIP(client);
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                CHECK(client.GetRelay().abIP[0] == 127);
                CHECK(client.GetRelay().abIP[3] == 1);

                // The game connection: the cipher of the version, found from the key of the relay.
                REQUIRE(client.ConnectGame());
                if (dwVersion > kdwLastWithoutVersion)
                    CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
                else
                    CHECK(client.GetNetState()->getCryptVersion() == dwVersion);

                // The server decrypts the stream as it goes on: the steps.
                CreateAndWalk(client, start, pt);
                // The season of the world entry, to a client that reads it (the keys of 1.26.4 don't tell the patch:
                //  not to a client of those keys that didn't report its version).
                CHECK((client.CountSent(0xBC) != 0) == (dwVersion >= kdwSeasonSound));
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The login of an encrypted 1.25 client: the login cipher on both connections, then its char walks")
    {
        // The 1.25 clients send 0x00 of 100 bytes and 0x02 of 3 (CTestPacketLengths.h): the server knows their
        //  version from the keys.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestRegionScope region(WholeMap());
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN})
            CTestEngine::CharDef(id);
        const dword uiObjs = CObjBase::sm_iCount;

        for (const dword dwVersion : kdw125Versions)
        {
            CAPTURE(dwVersion);
            {
                CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
                REQUIRE(client.ConnectLogin());
                CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == dwVersion);
                CHECK(!client.WasVersionRequested());
                CheckServerIP(client);
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                REQUIRE(client.ConnectGame());
                CHECK(client.GetNetState()->getCryptVersion() == dwVersion);
                REQUIRE(client.GetCharList().vStarts.size() > start.GetIndex());
                CHECK(client.GetCharList().vStarts[start.GetIndex()].sName == "fixture inn");
                CreateAndWalk(client, start, pt);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The login of an unencrypted old client: the ClientVersion of the server is its version, not requested")
    {
        // The server can't ask its version (0xBD) to a client to 1.26.4: an unencrypted one is of the version of
        //  ClientVersion (sphere.ini), on both connections.
        CTestCryptKeysScope keys;
        CTestNoCryptScope nocrypt;
        CTestRunModeScope run;
        CTestRegionScope region(WholeMap());
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN})
            CTestEngine::CharDef(id);
        const dword uiObjs = CObjBase::sm_iCount;

        for (const auto& [dwVersion, pszVersion] : {std::pair<dword, const char*>{1'25'36'00, "1.25.36"},
                                                   std::pair<dword, const char*>{1'26'04'00, "1.26.4"}})
        {
            CAPTURE(dwVersion);
            {
                CTestClientVersionScope version(pszVersion);
                CFakeClient client(dwVersion, CFakeClient::Unconnected{});
                REQUIRE(client.ConnectLogin());
                CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == dwVersion);
                CheckServerIP(client);
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                REQUIRE(client.ConnectGame());
                CHECK(client.GetNetState()->getCryptVersion() == dwVersion);
                CreateAndWalk(client, start, pt);
                CHECK(!client.WasVersionRequested());
                CHECK(client.CountSent(0xBC) == 0);     // Of 2 bytes for 1.26.4 (kdwSeasonSound), none for 1.25.
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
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
