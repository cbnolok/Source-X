// The login of the fake clients that encrypt as their version (CTestClientCipher): the server finds the version by the
//  keys of the shipped table (src/sphereCrypt.ini), for each cipher of the clients, then decrypts what follows on both
//  connections.

#include <doctest/doctest.h>
#include "fixture/CFakeClient.h"
#include "fixture/CTestClientCrypt.h"
#include "fixture/CTestEngine.h"
#include "fixture/CTestScopes.h"
#include "CWorldTestAccess.h"
#include "../../src/game/chars/CChar.h"
#include "../../src/game/clients/CAccount.h"
#include "../../src/common/crypto/CCrypto.h"
#include "../../src/game/clients/CClient.h"
#include "../../src/network/send.h"
#include <ostream>
#include <string>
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
    constexpr dword kdwReversedServerIP = 4'00'00'00;   // The order of the address in 0xA8 (CFakeClient.cpp).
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
                REQUIRE(client.ConnectLogin());
                CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == (dwVersion / 100) * 100);
                // The version request (0xBD), to a client that knows it and didn't report its version with the seed.
                const bool fRequested = (dwVersion > kdwLastWithoutVersion) && (dwVersion < kdwSeedWithVersion);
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
                if (dwVersion > kdwLastWithoutVersion)
                    CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
                else
                    CHECK(client.GetNetState()->getCryptVersion() == dwVersion);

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

    TEST_CASE("The shipped key table: the keys of each classic client are the ones of its version")
    {
        // The formula of the keys (CTestClientKeys: POL, ClassicUO) gives the keys of each row by the version it is
        //  for: a row with the keys of another version detects that one under its version.
        CTestCryptKeysScope keys;
        size_t uiChecked = 0;
        for (const CCryptoClientKey& key : CCryptoKeysHolder::get()->client_keys)
        {
            // The versions in the format of 2 digits for the minor and the revision (the ones of 3 digits, from
            //  7.0.100, are 7'001'00'00 and on); the row of 1.23.0, for the first 1.23 and 1.25 clients, has fixed
            //  keys; the enhanced clients (from 67'00'00'00) have their own formula; the row without encryption.
            if ((key.m_client <= 1'23'00'00) || (key.m_client >= 10'00'00'00) || (key.m_EncType == ENC_NONE))
                continue;
            CAPTURE(key.m_client);
            const CTestClientKeys expected = GetTestClientKeys(key.m_client);
            CHECK(key.m_key_1 == expected.dwKey1);
            CHECK(key.m_key_2 == expected.dwKey2);
            ++uiChecked;
        }
        CHECK(uiChecked > 150);
    }

    TEST_CASE("The login of an encrypted 7.0.74 client: its version from its keys, not the one of the next row")
    {
        // The table had the keys of 7.0.74 in a second row of 7.0.75: a 7.0.74 client was taken for a 7.0.75 one.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        for (const dword dwVersion : {dword(7'00'74'00), dword(7'00'75'00)})
        {
            CAPTURE(dwVersion);
            CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
            REQUIRE(client.ConnectLogin());
            CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == dwVersion);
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
