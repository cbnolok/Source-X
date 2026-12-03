// The login of a fake client by the packets a real client sends, for the client versions where the login or the formats
//  change: the login server (the seed, 0x80, 0xA0), the game server (the key, 0x91), the char creation or selection
//  (0x00, 0xF8, 0x5D), the world entered.

#include <doctest/doctest.h>
#include "fixture/CFakeClient.h"
#include "fixture/CTestEngine.h"
#include "fixture/CTestPacket.h"
#include "fixture/CTestPacketLengths.h"
#include "fixture/CTestScopes.h"
#include "CWorldTestAccess.h"
#include "../../src/game/chars/CChar.h"
#include "../../src/game/clients/CAccount.h"
#include "../../src/game/clients/CClient.h"
#include "../../src/game/CServer.h"
#include "../../src/game/game_enums.h"
#include <ostream>
#include <string>

namespace
{
    // The client versions, in the format of the server: the thresholds where a real client changes what it sends or how
    //  it reads (ClassicUO's ClientVersion.cs and PacketsTable.cs, POL's packet docs).
    constexpr dword kdwVersions[] = {
        2'00'00'00,     // The 4-byte seed, the version string with a letter, 0xB9 of 3 bytes, the short start
                        //  locations, 0x00 with the sex alone, 0x78 with the hue of an item only if flagged.
        5'00'09'01,     // The version string of 4 numbers; 0x00 with the race (human 0).
        6'00'05'00,     // 0xEF: the seed with the version.
        6'00'14'02,     // 0xB9 of 5 bytes.
        7'00'13'00,     // The start locations with their point and cliloc; 0x00 with the race from 1.
        7'00'16'00,     // 0xF8 instead of 0x00.
        7'00'33'01,     // 0x78: the hue of each item.
        CFakeClient::kdwDefaultVersion,     // 7.0.45.65.
    };

    constexpr std::string_view kpcArea = "fixture area";
    constexpr std::string_view kpcInn = "fixture inn";

    std::string Join(const std::vector<std::string>& vLines)
    {
        std::string s;
        for (const std::string& sLine : vLines)
            s += sLine + "\n";
        return s;
    }

    // The bodies of the new chars (CChar::InitPlayer), as in the scripts of a server.
    void DefinePlayerBodies()
    {
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN, CREID_ELFMAN, CREID_ELFWOMAN, CREID_GARGMAN, CREID_GARGWOMAN})
            CTestEngine::CharDef(id);
    }

    // The client logs in to the game server: the char list.
    void ConnectToGame(CFakeClient& client, dword dwVersion)
    {
        REQUIRE(client.ConnectLogin());
        // The server asks the version (0xBD) of a client that didn't send it with the seed (0xEF).
        CHECK(client.WasVersionRequested() == (dwVersion < 6'00'05'00));
        REQUIRE(!client.GetServerList().empty());
        CHECK(client.GetServerList().front().wIndex == 1);

        REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
        const CFakeClient::Relay& relay = client.GetRelay();
        CHECK(relay.abIP[0] == 127);
        CHECK(relay.abIP[1] == 0);
        CHECK(relay.abIP[2] == 0);
        CHECK(relay.abIP[3] == 1);
        CHECK(relay.dwKey != 0);

        REQUIRE(client.ConnectGame());
        // The version reported to the login server goes with the account to the game connection.
        CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
    }
}

TEST_SUITE("Fixture login")
{
    TEST_CASE("The version string of a client: a letter for the patch before 5.0.6.5")
    {
        CHECK(CFakeClient::GetVersionString(2'00'00'00) == "2.0.0");
        CHECK(CFakeClient::GetVersionString(4'00'11'03) == "4.0.11c");
        CHECK(CFakeClient::GetVersionString(5'00'06'04) == "5.0.6d");
        CHECK(CFakeClient::GetVersionString(5'00'06'05) == "5.0.6.5");
        CHECK(CFakeClient::GetVersionString(7'00'45'65) == "7.0.45.65");
    }

    TEST_CASE("The lengths of the packets a client reads (ClassicUO's table), around the versions that change them")
    {
        // POL's packet docs and ClassicUO's PacketsTable.cs: -1 is a packet of variable length.
        CHECK(TestClientPacketLength(6'00'14'01, 0xB9) == 3);   // The features: a word, then a dword.
        CHECK(TestClientPacketLength(6'00'14'02, 0xB9) == 5);
        CHECK(TestClientPacketLength(6'00'01'06, 0x25) == 20);  // An item in a container: then its grid index.
        CHECK(TestClientPacketLength(6'00'01'07, 0x25) == 21);  // From 6.0.1.7 by its table (ClassicUO: 6.0.1.8).
        CHECK(TestClientPacketLength(7'00'08'99, 0xF3) == 24);  // An object: then the High Seas fields.
        CHECK(TestClientPacketLength(7'00'09'00, 0xF3) == 26);
        // The 1.25 clients, by their own table (client_1.25.36.exe at 0x004CDB74): it ends at 0xB9.
        CHECK(TestClientPacketLength(1'25'36'00, 0x00) == 100);    // The char creation: no shirt and pants hues.
        CHECK(TestClientPacketLength(1'26'00'00, 0x00) == 104);
        CHECK(TestClientPacketLength(1'25'36'00, 0x02) == 3);      // The walk request: no fast walk key.
        CHECK(TestClientPacketLength(1'26'00'00, 0x02) == 7);
        CHECK(TestClientPacketLength(1'25'36'00, 0xB9) == 3);
        CHECK(TestClientPacketLength(1'25'36'00, 0xBF) == 0);
        CHECK(TestClientPacketLength(1'26'00'00, 0xBF) == -1);
        // The version request, known from 1.26.0.
        CHECK(TestClientPacketLength(1'25'37'07, 0xBD) == 0);
        CHECK(TestClientPacketLength(1'26'00'00, 0xBD) == -1);
        // The tables of the clients (CTestPacketLengths.cpp): where the last ID changes, and the lengths that differ
        //  from ClassicUO's.
        CHECK(TestClientPacketLength(1'26'01'00, 0xC0) == 0);      // 1.26.1: to 0xBF.
        CHECK(TestClientPacketLength(1'26'02'00, 0xC1) == -1);     // 1.26.2: to 0xC1.
        CHECK(TestClientPacketLength(1'26'02'00, 0xC2) == 0);
        CHECK(TestClientPacketLength(2'00'00'06, 0xC5) == 0);      // 2.0.0f: to 0xC4.
        CHECK(TestClientPacketLength(2'00'00'07, 0xC6) == 1);      // 2.0.0g: to 0xC6.
        CHECK(TestClientPacketLength(3'00'08'17, 0xD5) == 0);      // 3.0.8q: to 0xD4.
        CHECK(TestClientPacketLength(3'00'08'19, 0xD8) == -1);     // 3.0.8s: to 0xD8.
        CHECK(TestClientPacketLength(7'00'08'02, 0xF6) == 0);      // 7.0.8.2: to 0xF5.
        CHECK(TestClientPacketLength(7'00'09'00, 0xF7) == -1);     // 7.0.9.0: to 0xF7.
        CHECK(TestClientPacketLength(7'00'16'00, 0xF8) == 106);    // Not read from 7.0.16.0: ClassicUO's.
        CHECK(TestClientPacketLength(1'26'04'02, 0xBC) == 2);      // The season: then the sound, from 1.26.4i.
        CHECK(TestClientPacketLength(1'26'04'09, 0xBC) == 3);
        CHECK(TestClientPacketLength(2'00'03'02, 0xC7) == -1);     // The particle effect: 49 bytes from 2.0.4c.
        CHECK(TestClientPacketLength(2'00'04'03, 0xC7) == 49);
        CHECK(TestClientPacketLength(3'00'03'01, 0xD1) == -1);     // The logout status: 2 bytes from 3.0.4m.
        CHECK(TestClientPacketLength(3'00'04'13, 0xD1) == 2);
        CHECK(TestClientPacketLength(4'00'00'17, 0xD9) == 202);    // 268 from 4.0.1a.
        CHECK(TestClientPacketLength(4'00'01'01, 0xD9) == 268);
        CHECK(TestClientPacketLength(4'00'06'01, 0x0B) == 266);    // The damage: 7 bytes from 4.0.7a (ClassicUO: 5.0.0a).
        CHECK(TestClientPacketLength(4'00'07'01, 0x0B) == 7);
        CHECK(TestClientPacketLength(4'00'09'02, 0x16) == 1);      // Variable from 4.0.10a (ClassicUO: 5.0.0a).
        CHECK(TestClientPacketLength(4'00'10'01, 0x16) == -1);
        CHECK(TestClientPacketLength(7'00'03'01, 0xF2) == -1);     // The time sync: 25 bytes from 7.0.4.0.
        CHECK(TestClientPacketLength(7'00'04'00, 0xF2) == 25);
        for (const dword dwVersion : {dword(1'25'36'00), dword(2'00'00'00), CFakeClient::kdwDefaultVersion})
        {
            CAPTURE(dwVersion);
            CHECK(TestClientPacketLength(dwVersion, 0x1B) == 37);
            CHECK(TestClientPacketLength(dwVersion, 0x20) == 19);
            CHECK(TestClientPacketLength(dwVersion, 0x21) == 8);
            CHECK(TestClientPacketLength(dwVersion, 0x22) == 3);
            CHECK(TestClientPacketLength(dwVersion, 0x77) == 17);
            CHECK(TestClientPacketLength(dwVersion, 0x78) == -1);
            CHECK(TestClientPacketLength(dwVersion, 0x8C) == 11);
            CHECK(TestClientPacketLength(dwVersion, 0xA8) == -1);
            CHECK(TestClientPacketLength(dwVersion, 0xA9) == -1);
        }
    }

    TEST_CASE("The login by the packets, for each client version: a new char enters the world as by the shortcut")
    {
        CTestNoCryptScope nocrypt;
        CTestRunModeScope run;
        const CPointMap pt = CTestEngine::Point(120, 130);
        CTestStartLocScope start(kpcArea.data(), kpcInn.data(), pt);
        DefinePlayerBodies();
        const dword uiObjs = CObjBase::sm_iCount;

        for (const dword dwVersion : kdwVersions)
        {
            CAPTURE(dwVersion);
            {
                CFakeClient client(dwVersion, CFakeClient::Unconnected{});
                ConnectToGame(client, dwVersion);

                // A new account: the free slots, and the start location of the test, as the client of the version reads
                //  them.
                const CFakeClient::CharList& list = client.GetCharList();
                CHECK(!list.vNames.empty());
                for (const std::string& sName : list.vNames)
                    CHECK(sName.empty());
                REQUIRE(list.vStarts.size() > start.GetIndex());
                CHECK(list.vStarts[start.GetIndex()].bIndex == start.GetIndex());
                CHECK(list.vStarts[start.GetIndex()].sArea == kpcArea);
                CHECK(list.vStarts[start.GetIndex()].sName == kpcInn);

                CFakeClient::CharCreation creation;
                creation.sName = "fixture hero";
                creation.bStartLoc = byte(start.GetIndex());
                CChar* pChar = client.CreateChar(creation);
                REQUIRE(pChar != nullptr);

                // The state of the shortcut (CFakeClient::Login): the char at the point, played by the client in game mode.
                CHECK(pChar->GetTopPoint() == pt);
                CHECK(pChar->GetName() == std::string_view("fixture hero"));
                CHECK(pChar->GetID() == CREID_MAN);
                CHECK(pChar->GetClientActive() == client.GetClient());
                CHECK(pChar->m_pPlayer != nullptr);
                CHECK(client.GetClient()->GetConnectType() == CONNECT_GAME);
                CHECK(client.GetClient()->GetTargMode() == CLIMODE_NORMAL);
                CHECK(client.GetClient()->GetAccount() == client.GetAccount());
                CHECK(client.GetNetState()->getReportedVersion() == dwVersion);

                // The account: the char is its last, the tags of the relay are gone.
                const CAccount* pAccount = client.GetAccount();
                CHECK(pAccount->m_uidLastChar == pChar->GetUID());
                CHECK(pAccount->m_Chars.GetCharCount() == 1);
                CHECK(pAccount->m_TagDefs.GetKeyNum("clientversion") == 0);
                CHECK(pAccount->m_TagDefs.GetKeyNum("reportedcliver") == 0);
                CHECK(pAccount->m_TagDefs.GetKeyNum("customerid") == 0);

                // The client sees its player where the char is.
                const CFakeClient::Mobile& player = client.GetPlayer();
                CHECK(player.dwUid == dword(pChar->GetUID()));
                CHECK(player.wBody == word(CREID_MAN));
                CHECK(player.x == pt.m_x);
                CHECK(player.y == pt.m_y);
                CHECK(client.CountSent(0x1B) == 1);
                CHECK(client.CountSent(0x55) == 1);

                // The client read all the packets as the server sent them.
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));

                // The shortcut, for the same version.
                CFakeClient shortcut(dwVersion);
                CChar* pShortcut = shortcut.Login(pt);
                REQUIRE(pShortcut != nullptr);
                CHECK(pShortcut->GetClientActive() == shortcut.GetClient());
                CHECK(shortcut.GetClient()->GetConnectType() == client.GetClient()->GetConnectType());
                CHECK(shortcut.GetClient()->GetTargMode() == client.GetClient()->GetTargMode());
                CHECK(shortcut.GetNetState()->getReportedVersion() == client.GetNetState()->getReportedVersion());
                CHECK(shortcut.GetAccount()->m_uidLastChar == pShortcut->GetUID());
                CHECK_MESSAGE(shortcut.GetDesyncs().empty(), Join(shortcut.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The char creation, for each client version: the race and the sex the client offers")
    {
        CTestNoCryptScope nocrypt;
        CTestRunModeScope run;
        const CPointMap pt = CTestEngine::Point(120, 140);
        CTestStartLocScope start(kpcArea.data(), kpcInn.data(), pt);
        DefinePlayerBodies();

        // The races of the client: the sex alone before 4.0.11d, the elves of ML (5.0.0a), the gargoyles of SA (7.0.0.0).
        struct Expected
        {
            CFakeClient::Race race;
            dword dwMinVersion;
            CREID_TYPE idMale;
            CREID_TYPE idFemale;
        };
        constexpr Expected kRaces[] = {
            {CFakeClient::Race::Human, 0, CREID_MAN, CREID_WOMAN},
            {CFakeClient::Race::Elf, 5'00'00'01, CREID_ELFMAN, CREID_ELFWOMAN},
            {CFakeClient::Race::Gargoyle, 7'00'00'00, CREID_GARGMAN, CREID_GARGWOMAN},
        };
        for (const dword dwVersion : kdwVersions)
        {
            for (const Expected& expected : kRaces)
            {
                if (dwVersion < expected.dwMinVersion)
                    continue;
                for (const bool fFemale : {false, true})
                {
                    CAPTURE(dwVersion);
                    CAPTURE(int(expected.race));
                    CAPTURE(fFemale);
                    CFakeClient client(dwVersion, CFakeClient::Unconnected{});
                    ConnectToGame(client, dwVersion);
                    // The account has every race (the server checks it with the race of 0x00).
                    client.GetAccount()->SetResDisp(RDS_SA);

                    CFakeClient::CharCreation creation;
                    creation.race = expected.race;
                    creation.fFemale = fFemale;
                    creation.bStartLoc = byte(start.GetIndex());
                    CChar* pChar = client.CreateChar(creation);
                    REQUIRE(pChar != nullptr);
                    CHECK(pChar->GetID() == (fFemale ? expected.idFemale : expected.idMale));
                    CHECK(client.GetPlayer().wBody == word(pChar->GetID()));
                    CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
                }
            }
        }
    }

    TEST_CASE("The login by the packets: the char of the account is played again (0x5D)")
    {
        CTestNoCryptScope nocrypt;
        CTestRunModeScope run;
        const CPointMap pt = CTestEngine::Point(140, 130);
        CTestStartLocScope start(kpcArea.data(), kpcInn.data(), pt);
        DefinePlayerBodies();

        for (const dword dwVersion : {dword(2'00'00'00), CFakeClient::kdwDefaultVersion})
        {
            CAPTURE(dwVersion);
            CFakeClient client(dwVersion, CFakeClient::Unconnected{});
            ConnectToGame(client, dwVersion);
            CFakeClient::CharCreation creation;
            creation.sName = "fixture returner";
            creation.bStartLoc = byte(start.GetIndex());
            CChar* pChar = client.CreateChar(creation);
            REQUIRE(pChar != nullptr);
            const CUID uidChar = pChar->GetUID();
            client.Disconnect();
            CHECK(pChar->GetClientActive() == nullptr);

            ConnectToGame(client, dwVersion);
            const CFakeClient::CharList& list = client.GetCharList();
            REQUIRE(!list.vNames.empty());
            CHECK(list.vNames[0] == "fixture returner");

            CChar* pPlayed = client.PlayChar(0);
            REQUIRE(pPlayed != nullptr);
            CHECK(pPlayed->GetUID() == uidChar);
            CHECK(pPlayed->GetClientActive() == client.GetClient());
            CHECK(client.GetClient()->GetTargMode() == CLIMODE_NORMAL);
            CHECK(client.GetPlayer().dwUid == dword(uidChar));
            CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
        }
    }

    TEST_CASE("The login by the packets: a wrong password is refused by the login server")
    {
        CTestNoCryptScope nocrypt;
        CFakeClient client(CFakeClient::kdwDefaultVersion, CFakeClient::Unconnected{});
        REQUIRE(client.ConnectLogin());     // The first login of an account sets its password.
        REQUIRE(client.SelectServer());
        REQUIRE(client.ConnectGame());
        client.Disconnect();

        CHECK_FALSE(client.ConnectLogin("wrong password"));
        CHECK(client.GetLoginError() != 0xFF);
        CHECK(client.GetServerList().empty());
    }

    TEST_CASE("The login by the packets: an unencrypted client is refused without UseNoCrypt")
    {
        CFakeClient client(CFakeClient::kdwDefaultVersion, CFakeClient::Unconnected{});
        CHECK_FALSE(client.ConnectLogin());
    }

    TEST_CASE("The login of an encrypted client with ClientVersion: it reports its version with the patch, let in")
    {
        // ClientVersion (sphere.ini) is the version of a row of keys (sphereCrypt.ini), without the patch (or the
        //  letter): the client asked its version (0xBD) reports it with the patch, on both connections.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        const CPointMap pt = CTestEngine::Point(140, 130);
        CTestStartLocScope start(kpcArea.data(), kpcInn.data(), pt);
        DefinePlayerBodies();
        const dword uiObjs = CObjBase::sm_iCount;
        for (const auto& [dwVersion, pszVersion] : {std::pair<dword, const char*>{2'00'00'03, "2.0.0"},
                                                   std::pair<dword, const char*>{3'00'08'17, "3.0.8"},
                                                   std::pair<dword, const char*>{4'00'06'00, "4.0.6"},
                                                   std::pair<dword, const char*>{6'00'01'07, "6.0.1"}})
        {
            CAPTURE(dwVersion);
            {
                CTestClientVersionScope version(pszVersion);
                CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
                ConnectToGame(client, dwVersion);
                CHECK(client.WasVersionRequested());
                CFakeClient::CharCreation creation;
                creation.sName = "fixture versioned";
                creation.bStartLoc = byte(start.GetIndex());
                CHECK(client.CreateChar(creation) != nullptr);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }
}
