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
        1'26'00'00,     // 1.26.0: Blowfish of one table, the first.
        1'26'00'01,     // 1.26.0a: Blowfish of one table, the last.
        1'26'00'02,     // 1.26.0b: Blowfish, the table switched late (the test stays below the 21036 bytes of it).
        1'26'01'00,     // 1.26.1: Blowfish, the table switched at 21036 bytes, the first.
        1'26'04'02,     // 1.26.4b: the last that reads 0xBC of 2 bytes.
        1'26'04'09,     // 1.26.4i: the first that reads it of 3.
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
        1'26'00'00,     // 1.26.0: Blowfish of one table.
        1'26'00'01,     // 1.26.0a: Blowfish of one table, the last.
        1'26'00'02,     // 1.26.0b: Blowfish, the table switched late, of the same keys.
    };
    // The version request (0xBD), known from 1.26.0: client_1.26.0.exe answers it (its packet dispatcher at 0x004b0f70
    //  calls 0x00496230).
    constexpr dword kdwFirstWithVersion = 1'26'00'00;
    // The order of the address in 0xA8: the clients read it reversed from 3.0.8s (CFakeClient.cpp). The login server
    //  knows the version of the client from its keys, without the letter: it writes it to the 3.0.8 clients in the
    //  order of 3.0.8a to 3.0.8q.
    constexpr dword kdwReversedServerIP = 3'00'08'19;
    constexpr dword kdwFirstReversedKeys = 4'00'00'00;  // The first keys after 3.0.8.
    constexpr dword kdwSeedWithVersion = 6'00'05'00;    // 0xEF reports the version (CFakeClient::ConnectLogin).
    // The season (0xBC), of 3 bytes from 1.26.4i (by its table at 0x0050e6e0); the clients from 1.26.0 to 1.26.4b
    //  read it of 2 bytes (1.26.4b at 0x0050a388), the season alone, and their handler ignores it (client_1.26.0.exe
    //  at 0x00411c50, 1.26.4 at 0x00401e80).
    constexpr dword kdwSeasonSound = 1'26'04'09;
    // 1.26.0b: its Blowfish takes the next table after the send that reaches the 21036 bytes (CTestClientCrypt.h).
    constexpr dword kdwLateSwitch = 1'26'00'02;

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

    // The char of the client, at pt, makes 3 steps east (the first one turns it).
    void CreateAndWalkFrom(CFakeClient& client, const CPointMap& pt)
    {
        CChar* pChar = client.GetChar();
        REQUIRE(pChar != nullptr);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(pChar->GetTopPoint().m_x == pt.m_x + 2);
    }

    // The pings of a client (0x73, of 2 bytes: the ID and a number), numbered from 0: the server answers each with its
    //  number.
    class CPings
    {
        CFakeClient& _client;
        size_t _uiAnswers;  // Of the pings before.
        size_t _uiPings;

    public:
        explicit CPings(CFakeClient& client) :
            _client(client), _uiAnswers(client.CountSent(0x73)), _uiPings(0)
        {
        }
        // That many, the next numbers.
        std::vector<byte> Make(size_t uiCount)
        {
            std::vector<byte> vPings;
            for (size_t i = 0; i < uiCount; ++i, ++_uiPings)
            {
                vPings.push_back(0x73);
                vPings.push_back(byte(_uiPings));
            }
            return vPings;
        }
        // That many in a send, read alone: all answered.
        void Send(size_t uiCount)
        {
            _client.Receive(Make(uiCount));
            REQUIRE(_client.CountSent(0x73) == _uiAnswers + _uiPings);
        }
        size_t CountAnswers() const
        {
            return _client.CountSent(0x73) - _uiAnswers;
        }
        // The answers in another order than the pings.
        size_t CountWrong() const
        {
            size_t uiAnswer = 0, uiWrong = 0;
            for (const std::vector<byte>& vPacket : _client.GetSent())
            {
                if ((vPacket.size() < 2) || (vPacket[0] != 0x73))
                    continue;
                if ((uiAnswer >= _uiAnswers) && (vPacket[1] != byte(uiAnswer - _uiAnswers)))
                    ++uiWrong;
                ++uiAnswer;
            }
            return uiWrong;
        }
    };

    // A char of the client at pt, its 3 steps east (the first one turns it).
    void CreateAndWalk(CFakeClient& client, const CTestStartLocScope& start, const CPointMap& pt)
    {
        CFakeClient::CharCreation creation;
        creation.bStartLoc = byte(start.GetIndex());
        CChar* pChar = client.CreateChar(creation);
        REQUIRE(pChar != nullptr);
        CHECK(pChar->GetTopPoint() == pt);
        CHECK(pChar->GetClientActive() == client.GetClient());
        CreateAndWalkFrom(client, pt);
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
                // The version request (0xBD), to a client that knows it and didn't report its version with the seed.
                const bool fRequested = (dwKeys >= kdwFirstWithVersion) && (dwVersion < kdwSeedWithVersion);
                CHECK(client.WasVersionRequested() == fRequested);
                // The address of the server, as the client reads it (in the order of its version: the server knows
                //  it from the keys). Not by the 3.0.8 clients from 3.0.8s: their keys are of 3.0.8.
                REQUIRE(!client.GetServerList().empty());
                if ((dwVersion < kdwReversedServerIP) || (dwKeys >= kdwFirstReversedKeys))
                    CheckServerIP(client);
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                CHECK(client.GetRelay().abIP[0] == 127);
                CHECK(client.GetRelay().abIP[3] == 1);

                // The game connection: the cipher of the version, found from the key of the relay.
                REQUIRE(client.ConnectGame());
                const dword dwKnown = (dwKeys >= kdwFirstWithVersion) ? dwVersion : dwKeys;
                if (dwKeys >= kdwFirstWithVersion)
                    CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
                else
                    CHECK(client.GetNetState()->getCryptVersion() == dwKeys);

                // The server decrypts the stream as it goes on: the steps.
                CreateAndWalk(client, start, pt);
                // The season of the world entry, to a client that reads it (the keys of 1.26.4 don't tell the patch:
                //  by the version it reported).
                CHECK((client.CountSent(0xBC) != 0) == (dwKnown >= kdwSeasonSound));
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
        //  those bytes, by reads of 10 sends. Not 1.26.0b, which takes the next key after the send that reaches them:
        //  its own test.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestStartLocScope start("fixture area", "fixture inn", CTestEngine::Point(150, 150));

        constexpr size_t kuiReads = 11;
        constexpr size_t kuiSendsEach = 10;
        constexpr size_t kuiPingsEach = 100;    // 11 reads of 2000 bytes: 22000.
        for (const dword dwVersion : kdwEncryptedVersions)
        {
            if (dwVersion == kdwLateSwitch)
                continue;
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

    TEST_CASE("The Blowfish of an encrypted client past 21036 bytes: the server follows the table of the client")
    {
        // The clients of the Blowfish switch the table at 21036 bytes from the start of the stream (CTestClientCrypt.h),
        //  but 1.26.0 and 1.26.0a, which keep one, and 1.26.0b, which switches it after the send that reaches them (the
        //  next tests). The client sends pings (0x73, of 2 bytes) past them, then walks.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestRegionScope region(WholeMap());
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN})
            CTestEngine::CharDef(id);
        const dword uiObjs = CObjBase::sm_iCount;

        constexpr size_t kuiPings = 11'000;     // 22000 bytes.
        constexpr size_t kuiPingsEach = 100;
        for (const dword dwVersion : {1'26'00'00, 1'26'00'01, 1'26'01'00, 2'00'00'02, 2'00'00'03, 2'00'03'02})
        {
            CAPTURE(dwVersion);
            {
                CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
                REQUIRE(client.ConnectLogin());
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                REQUIRE(client.ConnectGame());
                CFakeClient::CharCreation creation;
                creation.bStartLoc = byte(start.GetIndex());
                REQUIRE(client.CreateChar(creation) != nullptr);

                const size_t uiAnswers = client.CountSent(0x73);
                for (size_t uiSent = 0; uiSent < kuiPings; uiSent += kuiPingsEach)
                {
                    std::vector<byte> vPings;
                    for (size_t i = 0; i < kuiPingsEach; ++i)
                    {
                        vPings.push_back(0x73);
                        vPings.push_back(byte(uiSent + i));
                    }
                    client.Receive(vPings);
                    REQUIRE(client.CountSent(0x73) == uiAnswers + uiSent + kuiPingsEach);
                }
                CreateAndWalkFrom(client, pt);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The Blowfish of 1.26.0b past 21036 bytes: the next table after the read that reaches them, as the client")
    {
        // 1.26.0b takes the next table after the send that reaches the 21036 bytes, from the seeds of the start, then
        //  counts again from 0 (CTestClientCrypt.h); the server, after the read that reaches them, for a client that
        //  reported that version. Each send is read alone (CFakeClient::Receive). The client sends pings: a send of 21100
        //  bytes, which reaches them wherever the login ended; then sends of 200 bytes and one of 36, which reaches them
        //  exactly; then sends of 200 bytes, the last 164 bytes past them. Then the char walks. On a new connection, on
        //  the one of the login (relayed to its address), and with the version asked by the game server (0xBD: the
        //  login server didn't pass it with the account).
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestRegionScope region(WholeMap());
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN})
            CTestEngine::CharDef(id);
        const dword uiObjs = CObjBase::sm_iCount;

        enum class Login { NewConnection, SameConnection, AskedByGameServer };
        for (const Login login : {Login::NewConnection, Login::SameConnection, Login::AskedByGameServer})
        {
            CAPTURE(int(login));
            {
                CFakeClient client(kdwLateSwitch, CFakeClient::Unconnected{true, login == Login::SameConnection});
                REQUIRE(client.ConnectLogin());
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                if (login == Login::AskedByGameServer)
                    client.GetAccount()->m_TagDefs.DeleteKey("reportedcliver");
                const size_t uiRequests = client.CountSent(0xBD);
                REQUIRE(client.ConnectGame());
                CHECK((client.CountSent(0xBD) > uiRequests) == (login == Login::AskedByGameServer));
                CHECK(client.GetNetState()->getReportedVersion() == kdwLateSwitch);
                CFakeClient::CharCreation creation;
                creation.bStartLoc = byte(start.GetIndex());
                REQUIRE(client.CreateChar(creation) != nullptr);

                CPings pings(client);
                pings.Send(10'550);
                for (int i = 0; i < 105; ++i)
                    pings.Send(100);
                pings.Send(18);
                for (int i = 0; i < 106; ++i)
                    pings.Send(100);
                CHECK(pings.CountWrong() == 0);
                CreateAndWalkFrom(client, pt);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The Blowfish of 1.26.0b past 21036 bytes, two sends in one read: the stream is lost from the second")
    {
        // The send that reaches the 21036 bytes and the next one, read at once (the network joined them,
        //  CFakeClient::ReceiveMerged): the server decrypts the read with the table of the first one, but the client
        //  encrypted the second one with the next table, from its seed. The server takes the next table at the next
        //  read, from its seed, while the client goes on after the second send: their keystreams never meet again (the
        //  cipher feeds back the bytes sent by blocks of 8: the next read starts 2 bytes into a block of the client).
        //  The server can't see where a send ends: as before the late switch, when it switched in the first send.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestStartLocScope start("fixture area", "fixture inn", CTestEngine::Point(150, 150));

        CFakeClient client(kdwLateSwitch, CFakeClient::Unconnected{true});
        REQUIRE(client.ConnectLogin());
        REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
        REQUIRE(client.ConnectGame());

        // The first send of 21100 bytes, all answered; not the ping of the second one.
        CPings pings(client);
        const std::vector<byte> vReaching = pings.Make(10'550);
        const std::vector<byte> vNext = pings.Make(1);
        client.ReceiveMerged({vReaching, vNext});
        CHECK(pings.CountAnswers() == 10'550);
        // Nor the next sends, read alone.
        for (int i = 0; i < 10; ++i)
            client.ReceiveMerged({pings.Make(100)});
        CHECK(pings.CountAnswers() == 10'550);
        CHECK(pings.CountWrong() == 0);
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

    TEST_CASE("The login of an unencrypted old client: the ClientVersion of the server is its version, until it reports one")
    {
        // An unencrypted client is of the version of ClientVersion (sphere.ini), on both connections: the server can't
        //  ask it to a 1.25 client (0xBD is after the end of its table, 0xB9), it asks it to a 1.26 one, which reports
        //  it with the letter: ClientVersion is of the keys.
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
                                                   std::pair<dword, const char*>{1'26'04'02, "1.26.4"},
                                                   std::pair<dword, const char*>{1'26'04'09, "1.26.4"}})
        {
            CAPTURE(dwVersion);
            {
                CTestClientVersionScope version(pszVersion);
                CFakeClient client(dwVersion, CFakeClient::Unconnected{});
                const dword dwSet = (dwVersion / 100) * 100;
                REQUIRE(client.ConnectLogin());
                CHECK(client.GetAccount()->m_TagDefs.GetKeyNum("clientversion") == dwSet);
                CheckServerIP(client);
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                REQUIRE(client.ConnectGame());
                // The version it reported on the login server goes with the account, as for an encrypted client.
                const bool fRequested = (dwVersion >= kdwFirstWithVersion);
                CHECK(client.WasVersionRequested() == fRequested);
                if (fRequested)
                    CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
                else
                    CHECK(client.GetNetState()->getCryptVersion() == dwSet);
                CreateAndWalk(client, start, pt);
                // The season, by the version the client reported: none for 1.25, of 2 bytes for 1.26.4b.
                CHECK((client.CountSent(0xBC) != 0) == (dwVersion >= kdwSeasonSound));
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The relay of an encrypted client to the address of the login server: 0x91 on the same connection")
    {
        // The client keeps its connection, and sends 0x91 alone, with the game cipher: the server decrypts it as the
        //  first packet after the relay (CCrypto::RelayGameCryptStart), with the table of the client, then the rest of
        //  the stream: the char walks.
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        CTestRegionScope region(WholeMap());
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        for (const CREID_TYPE id : {CREID_MAN, CREID_WOMAN})
            CTestEngine::CharDef(id);
        const dword uiObjs = CObjBase::sm_iCount;

        for (const dword dwVersion : kdwSameAddressVersions)
        {
            CAPTURE(dwVersion);
            {
                CFakeClient client(dwVersion, CFakeClient::Unconnected{true, true});
                REQUIRE(client.ConnectLogin());
                REQUIRE(!client.GetServerList().empty());
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                REQUIRE(client.ConnectGame());
                CHECK(client.GetNetState()->getCryptVersion() == (dwVersion / 100) * 100);
                CHECK(client.GetNetState()->getReportedVersion() == dwVersion);
                REQUIRE(client.GetCharList().vStarts.size() > start.GetIndex());
                CHECK(client.GetCharList().vStarts[start.GetIndex()].sName == "fixture inn");
                CreateAndWalk(client, start, pt);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
            CHECK(CObjBase::sm_iCount == uiObjs);
        }
    }

    TEST_CASE("The char list of an account of 7 chars: the slots each client holds, with the first chars")
    {
        // The clients read 5 slots to 4.0.2a whatever the count, then the count but at least 5, into the slots they
        //  hold: 5 in 4.0.3a, 6 from 4.0.3b, 7 from 6.0.4.0 (CFakeClient.cpp). The server lists the first chars of the
        //  account in them (none played yet).
        CTestCryptKeysScope keys;
        CTestRunModeScope run;
        const CPointMap pt = CTestEngine::Point(150, 150);
        CTestStartLocScope start("fixture area", "fixture inn", pt);
        CTestEngine::CharDef(CREID_MAN);
        const dword uiObjs = CObjBase::sm_iCount;

        const std::pair<dword, size_t> aExpected[] = {
            {1'25'35'00, 5}, {1'26'00'00, 5}, {2'00'00'03, 5}, {3'00'08'17, 5}, {4'00'03'01, 5},
            {4'00'03'02, 6}, {6'00'03'01, 6}, {6'00'04'00, 7}, {CFakeClient::kdwDefaultVersion, 7},
        };
        for (const auto& [dwVersion, uiSlots] : aExpected)
        {
            CAPTURE(dwVersion);
            {
                CFakeClient client(dwVersion, CFakeClient::Unconnected{true});
                CAccount* pAccount = client.GetAccount();
                pAccount->SetMaxChars(MAX_CHARS_PER_ACCT);
                for (byte i = 0; i < MAX_CHARS_PER_ACCT; ++i)
                {
                    CChar* pChar = CChar::CreateBasic(CTestEngine::CharDef(CREID_MAN));
                    REQUIRE(pChar != nullptr);
                    pChar->SetName(("fixture char " + std::to_string(i)).c_str());
                    REQUIRE(pChar->SetPlayerAccount(pAccount));
                    REQUIRE(pChar->MoveToChar(pt));
                }
                REQUIRE(pAccount->m_Chars.GetCharCount() == MAX_CHARS_PER_ACCT);

                REQUIRE(client.ConnectLogin());
                REQUIRE(client.SelectServer(client.GetServerList().front().wIndex));
                REQUIRE(client.ConnectGame());
                const CFakeClient::CharList& list = client.GetCharList();
                REQUIRE(list.vNames.size() == uiSlots);
                for (size_t i = 0; i < uiSlots; ++i)
                {
                    const CChar* pChar = CUID(pAccount->m_Chars.GetChar(i)).CharFind();
                    REQUIRE(pChar != nullptr);
                    CHECK(list.vNames[i] == pChar->GetName());
                }
                REQUIRE(list.vStarts.size() > start.GetIndex());
                CHECK(list.vStarts[start.GetIndex()].sName == "fixture inn");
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
