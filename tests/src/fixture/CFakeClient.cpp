#include "CFakeClient.h"
#include "CTestClientCrypt.h"
#include "CTestEngine.h"
#include "CTestPacket.h"
#include "CTestPacketLengths.h"
#include "../CWorldTestAccess.h"
#include "../../../src/common/sphere_library/CSString.h"
#include "../../../src/game/chars/CChar.h"
#include "../../../src/game/clients/CAccount.h"
#include "../../../src/game/clients/CClient.h"
#include "../../../src/game/CServer.h"
#include "../../../src/network/CNetworkInput.h"
#include "../../../src/network/CNetworkManager.h"
#include "../../../src/network/CNetworkOutput.h"
#include "../../../src/network/CPacketManager.h"
#include "../../../src/network/send.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>

// What the network manager and the network threads do with a state, for a fake client: the server's own functions, the
//  socket aside.
struct CNetTestAccess
{
    // As CNetworkManager::acceptNewConnection with CNetState::init, without a socket: the state opens with a client
    //  (CNetState::initClient), the client joins the list of the clients.
    static void Open(CNetState* pState, CNetStateTestSink* pSink, dword dwReportedVersion)
    {
        pState->_pUnitTestSink = pSink;
        pState->m_peerAddress.SetAddrStr("127.0.0.1");
        pState->m_reportedVersionNumber = dwReportedVersion;
        pState->initClient();
        g_NetworkManager.m_clients.InsertContentHead(pState->getClient());
    }

    // As the network thread closing the connection: CNetState::clear, which schedules the deletion of the client.
    static void Close(CNetState* pState)
    {
        pState->clear();
        pState->_pUnitTestSink = nullptr;
    }

    // As the network input, for the bytes of a tick before the decryption (CNetworkInput::processRawData). False if it
    //  refuses them: the connection is then closed.
    static bool ProcessRaw(CNetState* pState, Packet* pBuffer)
    {
        CNetworkInput input;
        return input.processRawData(pState, pBuffer);
    }

    // As the network input after the decryption (CNetworkInput::processGamePackets): the length left, not processed.
    static uint ProcessGamePackets(CNetState* pState, Packet* pData)
    {
        return CNetworkInput::processGamePackets(pState, pData, GetPackets());
    }
    // As CNetworkInput::processGameClientData: the cipher of the client (CCrypto, set up by the first message) decrypts
    //  the data, then the packets.
    static uint ProcessEncrypted(CNetState* pState, const std::vector<byte>& vData)
    {
        std::vector<byte> vPlain(vData.size());
        if (!pState->getClient()->m_Crypt.Decrypt(vPlain.data(), vData.data(), uint(vPlain.size()), uint(vData.size())))
            throw std::runtime_error("CFakeClient::Receive: the server didn't decrypt the data");
        Packet packet(vPlain.data(), uint(vPlain.size()));
        return ProcessGamePackets(pState, &packet);
    }
    static int GetPacketExceptions(const CNetState* pState)
    {
        return pState->m_packetExceptions;
    }

    // As the network output: the state takes the packet (CNetState::canReceive, the socket aside), then the checks before
    //  it's sent (CNetworkOutput::checkPacketSend).
    static bool CheckPacketSend(const CNetState* pState, CClient* pClient, PacketSend* pPacket)
    {
        return pState->acceptsPacket(pPacket) && CNetworkOutput::checkPacketSend(pClient, pPacket);
    }

    // CClient::LogIn with the account: its checks, f_onaccount_login, CAccount::OnLogin.
    static byte LogIn(CClient* pClient, CAccount* pAccount, CSString& sMsg)
    {
        return pClient->LogIn(pAccount, sMsg);
    }

    static const PacketManager& GetPackets()
    {
        PacketManager& packets = g_NetworkManager.m_packets;
        if (packets.getHandler(XCMD_GumpDialogRet) == nullptr)
            packets.registerStandardPackets();      // Done by CNetworkManager::start, not run by the tests.
        return packets;
    }
};

namespace
{
    int s_iFakeClients = 0;     // For the names of the accounts.
    int s_iConnections = 0;     // For the IDs of the states: each connection has its own, as in the server.

    constexpr dword kdwLoginSeed = 0x7F000001;      // The seed of the login connection: the client's address, as ClassicUO.
    constexpr dword kdwClientIP = 0x7F000001;       // 127.0.0.1, in 0x5D and 0x00.
    constexpr byte kbViewRange = 18;                // 0xC8: the view of the classic client (ClassicUO sends its setting).

    // The versions where a real client changes what it sends (ClassicUO's ClientVersion.cs), in the format of the server.
    // The 1.25 clients: 0x02 of 3 bytes (no fast walk key), 0x00 of 100 (no shirt and pants hues), by their table of the
    //  packet lengths (client_1.25.36.exe at 0x004CDB74, and 0x0047428D, where it writes 0x00); no 1.26 client checked.
    constexpr dword kdwFastWalkKey = 1'26'00'00;
    // 0xBD, the version request, is answered from 1.26.0 (0x00496230 in that one answers "1.26.0"; it never sends it
    //  unasked). After 1.26.4 the fake clients send it at the login unasked too, as ClassicUO (no client checked).
    constexpr dword kdwVersionAnswer = 1'26'00'00;
    constexpr dword kdwLastWithoutUnaskedVersion = 1'26'04'00;
    // The address of 0xA8 is read reversed from 3.0.8s: the 4.0.6 client (gold_client.exe) at 0x00427510 takes it by
    //  ntohl (0x0042fbf0) and ntohl again to ping it (0x00505dc0); 3.0.8s (at 0x004265e5) and 4.0.0a (0x00427806)
    //  store it after the same ntohl. In the order of the packet before: 3.0.8q stores it at 0x004238b0 without it.
    //  (The protocol docs give no order, ClassicUO reads it reversed for any version.)
    constexpr dword kdwReversedServerIP = 3'00'08'19;
    constexpr dword kdwCharListFlags = 2'00'00'00;
    constexpr dword kdwFirstSameAddress = 1'26'00'00;   // The relay to the address of the login server, checked.
    constexpr dword kdwLastSameAddress = 1'26'00'02;
    // The slots of the char list (0xA9): 5 to 4.0.2a, whatever the count (1.25.35 at 0x004705c0, 1.26.0 at 0x0048f9d0,
    //  3.0.8q at 0x00423d90); from 4.0.3a the count, but at least 5 (0x00428890), into 5 slots in that one, 6 from 4.0.3b
    //  (4.0.6, gold_client.exe at 0x00427ec6, clears 6 at 0x00427d63), 7 from 6.0.4.0 (6.0.14.3 at 0x004367a0): more
    //  overwrite what follows them in the client. The bounds by a scan of the binaries of each version.
    constexpr dword kdwCharListCount = 4'00'03'01;
    constexpr dword kdwSixCharSlots = 4'00'03'02;
    constexpr dword kdwSevenCharSlots = 6'00'04'00;
    constexpr size_t kuiCharSlots = 5;
    constexpr dword kdwSeedPacket = 6'00'04'00;         // 0xEF instead of the 4 bytes of the seed (POL's docs: 6.0.5.0).
    constexpr dword kdwFourNumbers = 5'00'06'05;        // The version string has 4 numbers, not a letter for the patch.
    constexpr dword kdwRaceByte = 4'00'11'04;           // 4.0.11d: the race in the race/sex byte of 0x00.
    constexpr dword kdwRaceFromOne = 7'00'00'00;        // The race isn't decremented in that byte (human from 2).
    constexpr dword kdwCreateHS = 7'00'16'00;           // 0xF8 instead of 0x00, with 4 skills.
    constexpr dword kdwGameWindow = 2'00'00'00;         // 0xBF.05 and 0xBF.0B on entering the world.
    constexpr dword kdwClientType = 3'00'00'05;         // 0xBF.0F at the login complete (ClassicUO's CV_306E: 3.0.0e).
    constexpr dword kdwViewRange = 3'00'05'04;          // 0xC8 at the login complete (3.0.5d).
    constexpr dword kdwNewMobileIncoming = 7'00'33'01;  // 0x78: the hue of each item, without the 0x8000 flag.
    constexpr dword kdwNewCities = 7'00'13'00;          // 0xA9: the start locations with their point and cliloc.

    constexpr byte kbLayerMount = 0x19;
    constexpr ushort kuiNewCharStat = 25;       // The str, dex and int of the chars of Login and CreateChar.

    // ClassicUO's delays before the next walk request (MovementSpeed.cs, Constants.TURN_DELAY).
    constexpr int64 kiTurnDelay = 80;
    int64 StepDelay(bool fRun, bool fMounted) noexcept
    {
        if (fMounted)
            return fRun ? 100 : 200;
        return fRun ? 200 : 400;
    }

    // The offset of a step in a direction of the protocol: north, then clockwise.
    constexpr short kiStepX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    constexpr short kiStepY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

    std::string Hex(uint uiVal)
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "0x%02X", uiVal);
        return buf;
    }
}

CFakeClient::CFakeClient(dword dwReportedVersion) : CFakeClient(dwReportedVersion, Unconnected{})
{
    // The shortcuts: the state connected to the game server, as after the login (0x91) with the version reported.
    OpenConnection(_pState);
    _pState->m_reportedVersionNumber = dwReportedVersion;
}

CFakeClient::CFakeClient(dword dwVersion, Unconnected unconnected, std::string_view svAccount) :
    _dwVersion(dwVersion), _fEncrypted(unconnected.fEncrypted), _fSameAddress(unconnected.fSameAddress),
    _pAccount(nullptr), _relay{}, _fRelayed(false), _fVersionRequested(false),
    _bLoginError(0xFF), _dwFeatures(0), _aSteps{}, _uiSteps(0), _bViewRange(kbViewRange), _bWalkSeq(0), _iWalkDelay(0)
{
    // The relay to the address of the login server, checked in 1.26.0 to 1.26.0b only (SelectServer).
    if (_fSameAddress && ((dwVersion < kdwFirstSameAddress) || (dwVersion > kdwLastSameAddress)))
        throw std::invalid_argument("CFakeClient: the connection kept by the relay, not checked for that version");
    CTestEngine::Init();
    CNetTestAccess::GetPackets();
    const std::string sAccount = svAccount.empty() ? ("fakeclient" + std::to_string(s_iFakeClients)) : std::string(svAccount);
    _pAccount = new CAccount(sAccount.c_str());     // In the list of the accounts.
    ++s_iFakeClients;
}

CFakeClient::~CFakeClient()
{
    // As the server: the connections close, and the end of the tick destroys the clients (the char logs out) with the
    //  objects the test deleted. Then the account deletes its chars (Delete, with what they carry), destroyed in turn.
    //  CAccounts::Account_Delete takes the account out of the list, without destroying it.
    if (_pLoginState)
        CNetTestAccess::Close(_pLoginState.get());
    if (_pState)
        CNetTestAccess::Close(_pState.get());
    CWorldTestAccess::DestroyScheduledDeletions();
    g_Accounts.Account_Delete(_pAccount);
    delete _pAccount;
    CWorldTestAccess::DestroyScheduledDeletions();
}

std::string CFakeClient::GetVersionString(dword dwVersion)
{
    const uint uiMajor = dwVersion / 1'00'00'00, uiMinor = (dwVersion / 1'00'00) % 100;
    const uint uiRevision = (dwVersion / 100) % 100, uiPatch = dwVersion % 100;
    std::string s = std::to_string(uiMajor) + '.' + std::to_string(uiMinor) + '.' + std::to_string(uiRevision);
    if (dwVersion >= kdwFourNumbers)
        s += '.' + std::to_string(uiPatch);
    else if (uiPatch > 0)
        s += char('a' + uiPatch - 1);
    return s;
}

CClient* CFakeClient::GetClient() const noexcept
{
    return _pState ? _pState->getClient() : nullptr;
}

CChar* CFakeClient::GetChar() const noexcept
{
    CClient* pClient = GetClient();
    return (pClient != nullptr) ? pClient->GetChar() : nullptr;
}

CNetState* CFakeClient::GetConnection() const noexcept
{
    return _pLoginState ? _pLoginState.get() : _pState.get();
}

void CFakeClient::OpenConnection(std::unique_ptr<CNetState>& pState)
{
    // A new connection: a state of its own (the server takes a free one, with an incremental ID), unknown version.
    pState = std::make_unique<CNetState>(0x7000 + s_iConnections);
    ++s_iConnections;
    CNetTestAccess::Open(pState.get(), this, 0);
}

void CFakeClient::CloseConnection(std::unique_ptr<CNetState>& pState)
{
    // The client closes the socket: the network thread clears the state, its client is destroyed at the end of the tick.
    if (!pState)
        return;
    CNetTestAccess::Close(pState.get());
    CWorldTestAccess::DestroyScheduledDeletions();
    pState.reset();
}

void CFakeClient::LoginAccount()
{
    // The login message sets the connection type (CCrypto), then the account logs in.
    CClient* pClient = GetClient();
    if (pClient == nullptr)
        throw std::logic_error("CFakeClient::LoginAccount: not connected");
    pClient->SetConnectType(CONNECT_GAME);
    CSString sMsg;
    if (CNetTestAccess::LogIn(pClient, _pAccount, sMsg) != PacketLoginError::Success)
        throw std::runtime_error(std::string("CFakeClient::LoginAccount: the login was refused: ") + sMsg.GetBuffer());
}

CChar* CFakeClient::Login(const CPointMap& pt, CREID_TYPE id)
{
    CClient* pClient = GetClient();
    if (pClient == nullptr)
        throw std::logic_error("CFakeClient::Login: not connected");
    if (pClient->GetAccount() != _pAccount)
        LoginAccount();

    CChar* pChar = CChar::CreateBasic(CTestEngine::CharDef(id));
    if (pChar == nullptr)
        throw std::runtime_error("CFakeClient::Login: the char wasn't created");
    pChar->SetName(_pAccount->GetName());
    // The stats of a new char (CChar::InitPlayer), the hits, stamina and mana full: a char without stamina can't walk.
    for (const STAT_TYPE stat : {STAT_STR, STAT_DEX, STAT_INT})
    {
        pChar->Stat_SetBase(stat, kuiNewCharStat);
        pChar->Stat_SetVal(stat, pChar->Stat_GetMax(stat));
    }
    pChar->GetBank();       // Its containers (InitPlayer).
    pChar->GetPackSafe();
    if (!pChar->SetPlayerAccount(_pAccount) || !pChar->MoveToChar(pt))
        throw std::runtime_error("CFakeClient::Login: the char wasn't placed in the world");
    if (pClient->Setup_Start(pChar) != PacketLoginError::Success)
        throw std::runtime_error("CFakeClient::Login: the char's login was refused (@Login)");
    return pChar;
}

bool CFakeClient::SentSince(size_t uiFirst, byte bId) const
{
    for (size_t i = uiFirst; i < _vSent.size(); ++i)
    {
        if (!_vSent[i].empty() && (_vSent[i][0] == bId))
            return true;
    }
    return false;
}

bool CFakeClient::ConnectLogin(const char* pcPassword)
{
    if (_pLoginState || _pState)
        throw std::logic_error("CFakeClient::ConnectLogin: already connected");
    OpenConnection(_pLoginState);
    _vServers.clear();
    _fRelayed = false;
    _fVersionRequested = false;
    _bLoginError = 0xFF;

    // The seed: 0xEF with the version (major, minor, revision, patch), or the 4 bytes. Then 0x80: the account, the
    //  password, and a byte (0xFF, as ClassicUO). The client sends them at once (ClassicUO's NetClient flushes its
    //  queue once per frame): the server reads them together.
    const size_t uiFirst = _vSent.size();
    std::vector<byte> vData;
    if (_dwVersion >= kdwSeedPacket)
    {
        vData = CTestPacket(0xEF)
            .Dword(kdwLoginSeed)
            .Dword(_dwVersion / 1'00'00'00).Dword((_dwVersion / 1'00'00) % 100)
            .Dword((_dwVersion / 100) % 100).Dword(_dwVersion % 100)
            .Get();
    }
    else
    {
        vData = {byte(kdwLoginSeed >> 24), byte(kdwLoginSeed >> 16), byte(kdwLoginSeed >> 8), byte(kdwLoginSeed)};
    }
    std::vector<byte> vLogin = CTestPacket(0x80).String(_pAccount->GetName(), 30).String(pcPassword, 30).Byte(0xFF).Get();
    if (_fEncrypted)
    {
        // The login cipher, from the seed: on what follows it.
        _pCipher = std::make_unique<CTestClientCipher>(_dwVersion, kdwLoginSeed, false);
        _pCipher->Encrypt(vLogin.data(), vLogin.size());
    }
    vData.insert(vData.end(), vLogin.begin(), vLogin.end());
    ReceiveRaw(vData);

    // The client answers the version request (0xBD) with its version, a null-terminated string.
    if ((_dwVersion >= kdwVersionAnswer) && SentSince(uiFirst, 0xBD) && !_pLoginState->isClosing())
        Receive(CTestPacket::Variable(0xBD).StringNull(GetVersionString(_dwVersion)).Get());

    return SentSince(uiFirst, 0xA8) && (_bLoginError == 0xFF) && !_pLoginState->isClosing();
}

bool CFakeClient::SelectServer(word wIndex)
{
    if (!_pLoginState)
        throw std::logic_error("CFakeClient::SelectServer: not connected to the login server");
    const size_t uiFirst = _vSent.size();
    Receive(CTestPacket(0xA0).Word(wIndex).Get());
    if (!SentSince(uiFirst, 0x8C) || !_fRelayed)
        return false;

    // The client closes the login connection, before it connects to the game server. Unless the relay has the address
    //  of its connection: client_1.26.0.exe at 0x00490590 compares them (0x004906da), and keeps it if they're the same,
    //  as 1.26.0a (0x00490d4a) and 1.26.0b (0x004906c0).
    if (!_fSameAddress)
        CloseConnection(_pLoginState);
    _pCipher.reset();
    return true;
}

bool CFakeClient::ConnectGame()
{
    if (!_fRelayed || _pState || (_pLoginState && !_fSameAddress))
        throw std::logic_error("CFakeClient::ConnectGame: not relayed, or still connected");
    const bool fKept = (_pLoginState != nullptr);
    if (fKept)
        _pState = std::move(_pLoginState);
    else
        OpenConnection(_pState);
    _charList = CharList{};
    _bLoginError = 0xFF;

    // The key of the relay as the seed (4 bytes, for any version), then 0x91: the key, the account, the password. At
    //  once, as the login.
    const size_t uiFirst = _vSent.size();
    const dword dwKey = _relay.dwKey;
    std::vector<byte> vLogin = CTestPacket(0x91)
        .Dword(dwKey)
        .String(_pAccount->GetName(), 30)
        .String(kpcPassword, 30)
        .Get();
    if (_fEncrypted)
    {
        // The game cipher of the version, from the key.
        _pCipher = std::make_unique<CTestClientCipher>(_dwVersion, dwKey, true);
    }
    if (fKept)
    {
        // On the connection kept, no seed: 0x91 alone, with the game cipher only (1.26.0 sets the flag of the game at
        //  0x0049080a, then 0x004b01e0 encrypts 0x91 with the game cipher instead of the login one).
        Receive(vLogin);
    }
    else
    {
        if (_pCipher)
            _pCipher->Encrypt(vLogin.data(), vLogin.size());
        std::vector<byte> vData{byte(dwKey >> 24), byte(dwKey >> 16), byte(dwKey >> 8), byte(dwKey)};
        vData.insert(vData.end(), vLogin.begin(), vLogin.end());
        ReceiveRaw(vData);
    }
    if ((_dwVersion >= kdwVersionAnswer) && SentSince(uiFirst, 0xBD) && !_pState->isClosing())
        Receive(CTestPacket::Variable(0xBD).StringNull(GetVersionString(_dwVersion)).Get());

    return SentSince(uiFirst, 0xA9) && (_bLoginError == 0xFF) && !_pState->isClosing();
}

CChar* CFakeClient::CreateChar(const CharCreation& creation)
{
    if (!_pState)
        throw std::logic_error("CFakeClient::CreateChar: not connected to the game server");

    // The race/sex byte: the sex alone before 4.0.11d; then (race - 1) * 2 + female, the race not decremented from 7.0.
    byte bRaceSex;
    if (_dwVersion < kdwRaceByte)
    {
        bRaceSex = byte(creation.fFemale ? 1 : 0);
    }
    else
    {
        byte bRace = byte(creation.race);
        if (_dwVersion < kdwRaceFromOne)
            --bRace;
        bRaceSex = byte(bRace * 2 + (creation.fFemale ? 1 : 0));
    }

    const bool fHS = (_dwVersion >= kdwCreateHS);
    CTestPacket packet(fHS ? 0xF8 : 0x00);
    packet.Dword(0xEDEDEDED).Dword(0xFFFFFFFF).Byte(0)
        .String(creation.sName, 30)
        .Word(0)
        .Dword(0)               // The client flags (ClassicUO's protocol).
        .Dword(1).Dword(0)      // The login count, then 0.
        .Byte(0)                // The profession: advanced.
        .String("", 15)
        .Byte(bRaceSex)
        .Byte(byte(kuiNewCharStat)).Byte(byte(kuiNewCharStat)).Byte(byte(kuiNewCharStat))     // Str, dex, int.
        .Byte(0).Byte(30).Byte(1).Byte(30).Byte(2).Byte(30);    // 3 skills and their values.
    if (fHS)
        packet.Byte(3).Byte(30);
    packet.Word(creation.wSkinHue)
        .Word(0).Word(0)        // No hair.
        .Word(0).Word(0)        // No beard.
        .Word(creation.bStartLoc)   // The city: the shard byte (0), then the index.
        .Word(0).Word(0)        // The slot.
        .Dword(kdwClientIP);
    if (_dwVersion >= kdwFastWalkKey)
        packet.Word(0).Word(0);     // The shirt and pants hues.

    const size_t uiFirst = _vSent.size();
    Receive(packet.Get());
    return EnterWorld(uiFirst);
}

CChar* CFakeClient::PlayChar(uint uiSlot)
{
    if (!_pState)
        throw std::logic_error("CFakeClient::PlayChar: not connected to the game server");
    const std::string sName = (uiSlot < _charList.vNames.size()) ? _charList.vNames[uiSlot] : std::string();

    const size_t uiFirst = _vSent.size();
    Receive(CTestPacket(0x5D)
        .Dword(0xEDEDEDED)
        .String(sName, 30)
        .Word(0)
        .Dword(0)               // The client flags.
        .String("", 24)
        .Dword(uiSlot)
        .Dword(kdwClientIP)
        .Get());
    return EnterWorld(uiFirst);
}

CChar* CFakeClient::EnterWorld(size_t uiFirst)
{
    // What ClassicUO sends on entering the world (0x1B), then at the login complete (0x55).
    if (!SentSince(uiFirst, 0x1B) || _pState->isClosing())
        return nullptr;
    const dword dwSelf = _player.dwUid;
    if (_dwVersion >= kdwGameWindow)
    {
        Receive(CTestPacket::Variable(0xBF).Word(0x05).Dword(800).Dword(600).Get());   // The game window size.
        Receive(CTestPacket::Variable(0xBF).Word(0x0B).String("ENU", 3).Byte(0).Get()); // The language.
    }
    if (_dwVersion > kdwLastWithoutUnaskedVersion)
        Receive(CTestPacket::Variable(0xBD).StringNull(GetVersionString(_dwVersion)).Get());
    Receive(CTestPacket(0x09).Dword(dwSelf).Get());                                 // A click on the player.
    // (ClassicUO opens the chat too, 0xB5: not a part of the login.)
    Receive(CTestPacket(0x34).Dword(0xEDEDEDED).Byte(0x05).Dword(dwSelf).Get());    // Its skills.

    if (SentSince(uiFirst, 0x55) && !_pState->isClosing())
    {
        Receive(CTestPacket(0x34).Dword(0xEDEDEDED).Byte(0x04).Dword(dwSelf).Get());    // Its status.
        Receive(CTestPacket(0x34).Dword(0xEDEDEDED).Byte(0x05).Dword(dwSelf).Get());
        if (_dwVersion >= kdwClientType)
            Receive(CTestPacket::Variable(0xBF).Word(0x0F).Byte(0x0A).Dword(0x1F).Get());
        if (_dwVersion >= kdwViewRange)
            Receive(CTestPacket(0xC8).Byte(kbViewRange).Get());
    }
    return GetChar();
}

void CFakeClient::Disconnect()
{
    CloseConnection(_pLoginState);
    CloseConnection(_pState);
    _pCipher.reset();
    _player = Mobile{};
    _vMobiles.clear();
    _uiSteps = 0;
    _bViewRange = kbViewRange;
    _bWalkSeq = 0;
    _iWalkDelay = 0;
}

void CFakeClient::RemoveFarMobiles()
{
    // As ClassicUO (World.Update): the mobiles farther than the view range from the player are forgotten, without a
    //  packet of the server.
    for (auto it = _vMobiles.begin(); it != _vMobiles.end();)
    {
        const int iDist = std::max(std::abs(it->x - _player.x), std::abs(it->y - _player.y));
        if (iDist > _bViewRange)
            it = _vMobiles.erase(it);
        else
            ++it;
    }
}

const CFakeClient::Mobile* CFakeClient::FindMobile(dword dwUid) const noexcept
{
    for (const Mobile& mobile : _vMobiles)
    {
        if (mobile.dwUid == dwUid)
            return &mobile;
    }
    return nullptr;
}

CFakeClient::WalkResult CFakeClient::Walk(DIR_TYPE dir, bool fRun)
{
    CWorldTestAccess::AdvanceTime(_iWalkDelay);
    return Request(dir, fRun);
}

CFakeClient::WalkResult CFakeClient::WalkNow(DIR_TYPE dir, bool fRun)
{
    return Request(dir, fRun);
}

CFakeClient::WalkResult CFakeClient::Request(DIR_TYPE dir, bool fRun)
{
    // As ClassicUO (PlayerMobile.Walk): a step if the player faces that direction, else a turn; the client moves at
    //  once, the server confirms (0x22) or puts it back (0x21).
    if (_uiSteps >= kuiMaxSteps)
        throw std::logic_error("CFakeClient::Walk: too many steps not confirmed, a real client waits");
    const byte bDir = byte(dir & 0x07);
    const bool fStep = ((_player.bDir & 0x07) == bDir);
    Step step{_bWalkSeq, _player.x, _player.y, bDir};
    if (fStep)
    {
        step.x = short(step.x + kiStepX[bDir]);
        step.y = short(step.y + kiStepY[bDir]);
    }
    bool fMounted = false;
    for (const Equip& equip : _player.vEquip)
        fMounted = fMounted || (equip.bLayer == kbLayerMount);
    _iWalkDelay = fStep ? StepDelay(fRun, fMounted) : kiTurnDelay;

    _aSteps[_uiSteps] = step;
    ++_uiSteps;
    _bWalkSeq = (_bWalkSeq == 0xFF) ? byte(1) : byte(_bWalkSeq + 1);    // 0 only for the first, after a reset.

    const size_t uiFirst = _vSent.size();
    CTestPacket packet(0x02);
    packet.Byte(byte(bDir | (fRun ? 0x80 : 0))).Byte(step.bSeq);
    if (_dwVersion >= kdwFastWalkKey)
        packet.Dword(0);
    Receive(packet.Get());

    for (size_t i = uiFirst; i < _vSent.size(); ++i)
    {
        const std::vector<byte>& vPacket = _vSent[i];
        if ((vPacket.size() >= 2) && (vPacket[1] == step.bSeq))
        {
            if (vPacket[0] == 0x22)
                return WalkResult::Accepted;
            if (vPacket[0] == 0x21)
                return WalkResult::Rejected;
        }
    }
    return WalkResult::NoReply;
}

void CFakeClient::Receive(const std::vector<byte>& vData)
{
    // An unknown packet first, data ending in a packet shorter than its length, or an exception in a handler, is an error
    //  of the test: the server would discard the data, wait for more, or log the exception and go on (too many disconnect
    //  the client).
    CNetState* pState = GetConnection();
    if (pState == nullptr)
        throw std::logic_error("CFakeClient::Receive: not connected");
    if (vData.empty() || (CNetTestAccess::GetPackets().getHandler(vData[0]) == nullptr))
        throw std::invalid_argument("CFakeClient::Receive: no handler for packet " + (vData.empty() ? std::string("(none)") : std::to_string(vData[0])));

    const int iExceptions = CNetTestAccess::GetPacketExceptions(pState);
    uint uiRemaining;
    if (_pCipher)
    {
        std::vector<byte> vEncrypted(vData);
        _pCipher->Encrypt(vEncrypted.data(), vEncrypted.size());
        uiRemaining = CNetTestAccess::ProcessEncrypted(pState, vEncrypted);
    }
    else
    {
        Packet packet(vData.data(), uint(vData.size()));
        uiRemaining = CNetTestAccess::ProcessGamePackets(pState, &packet);
    }
    if (CNetTestAccess::GetPacketExceptions(pState) != iExceptions)
        throw std::runtime_error("CFakeClient::Receive: a packet handler threw an exception (logged)");
    if ((uiRemaining > 0) && !pState->isClosing())
        throw std::invalid_argument("CFakeClient::Receive: the data ends in a packet shorter than its length");
}

void CFakeClient::ReceiveMerged(const std::vector<std::vector<byte>>& vSends)
{
    CNetState* pState = GetConnection();
    if (pState == nullptr)
        throw std::logic_error("CFakeClient::ReceiveMerged: not connected");
    std::vector<byte> vData;
    for (const std::vector<byte>& vSend : vSends)
    {
        if (vSend.empty() || (CNetTestAccess::GetPackets().getHandler(vSend[0]) == nullptr))
            throw std::invalid_argument("CFakeClient::ReceiveMerged: no handler for packet " + (vSend.empty() ? std::string("(none)") : std::to_string(vSend[0])));
        const size_t uiStart = vData.size();
        vData.insert(vData.end(), vSend.begin(), vSend.end());
        if (_pCipher)
            _pCipher->Encrypt(&vData[uiStart], vSend.size());
    }
    if (vData.empty())
        throw std::invalid_argument("CFakeClient::ReceiveMerged: no sends");

    if (_pCipher)
    {
        CNetTestAccess::ProcessEncrypted(pState, vData);
    }
    else
    {
        Packet packet(vData.data(), uint(vData.size()));
        CNetTestAccess::ProcessGamePackets(pState, &packet);
    }
}

int CFakeClient::GetPacketLength(byte bId) const
{
    Packet* pHandler = CNetTestAccess::GetPackets().getHandler(bId);
    if (pHandler == nullptr)
        return -1;
    Packet packet;     // Read by none of the handlers: some lengths depend on the client version only.
    return int(pHandler->getExpectedLength(GetConnection(), &packet));
}

bool CFakeClient::ReceiveRaw(const std::vector<byte>& vData)
{
    CNetState* pState = GetConnection();
    if (pState == nullptr)
        throw std::logic_error("CFakeClient::ReceiveRaw: not connected");
    Packet buffer(vData.data(), uint(vData.size()));
    return CNetTestAccess::ProcessRaw(pState, &buffer);
}

void CFakeClient::OnPacketSent(PacketSend* pPacket)
{
    // As the network output: the checks before the packet is sent (onSend can drop it, and the packet filters of the
    //  scripts), then onSent. The output calls onSend once more as it takes the packet from the queue: a check, with no
    //  side effects. The packet is for one of the connections: the login one, or the game one.
    const std::unique_ptr<PacketSend> pOwned(pPacket);
    const CNetState* pState = pOwned->getTarget();
    CClient* pClient = (pState != nullptr) ? pState->getClient() : nullptr;
    if ((pClient == nullptr) || !CNetTestAccess::CheckPacketSend(pState, pClient, pOwned.get()))
        return;
    const byte* pData = pOwned->getData();
    _vSent.emplace_back(pData, pData + pOwned->getLength());
    Read(_vSent.back());
    pOwned->onSent(pClient);
}

size_t CFakeClient::CountSent(byte bId) const
{
    size_t uiCount = 0;
    for (const std::vector<byte>& vPacket : _vSent)
    {
        if (!vPacket.empty() && (vPacket[0] == bId))
            ++uiCount;
    }
    return uiCount;
}

const std::vector<byte>* CFakeClient::FindLastSent(byte bId) const
{
    for (auto it = _vSent.crbegin(); it != _vSent.crend(); ++it)
    {
        if (!it->empty() && ((*it)[0] == bId))
            return &(*it);
    }
    return nullptr;
}

void CFakeClient::Desync(const std::vector<byte>& vPacket, const std::string& sWhat)
{
    _vDesyncs.push_back(Hex(vPacket[0]) + " (" + std::to_string(vPacket.size()) + " bytes, client " +
        GetVersionString(_dwVersion) + "): " + sWhat);
}

void CFakeClient::Read(const std::vector<byte>& vPacket)
{
    // The client reads as many bytes as its table says (ClassicUO's NetClient): another length desynchronizes it.
    const byte bId = vPacket[0];
    const int iLength = TestClientPacketLength(_dwVersion, bId);
    if (iLength == 0)
    {
        Desync(vPacket, "no such packet");
        return;
    }
    if (iLength < 0)
    {
        if ((vPacket.size() < 3) || (size_t((vPacket[1] << 8) | vPacket[2]) != vPacket.size()))
        {
            Desync(vPacket, "the length in the packet isn't its size");
            return;
        }
    }
    else if (vPacket.size() != size_t(iLength))
    {
        Desync(vPacket, "the client reads " + std::to_string(iLength) + " bytes");
        return;
    }

    // Then what it reads, as ClassicUO (PacketHandlers.cs, LoginScene.cs). The content must fill the packet.
    try
    {
        CTestPacketReader reader(vPacket, (iLength < 0) ? 3 : 1);
        bool fCheckEnd = false;
        switch (bId)
        {
            case 0x1B:  // Enter the world.
            {
                _player = Mobile{};
                _vMobiles.clear();
                _uiSteps = 0;
                _bWalkSeq = 0;
                _player.dwUid = reader.Dword();
                reader.Skip(4);
                _player.wBody = reader.Word();
                _player.x = short(reader.Word());
                _player.y = short(reader.Word());
                _player.z = int8(reader.Word());
                _player.bDir = byte(reader.Byte() & 0x07);
                break;
            }
            case 0x20:  // Update the player: the walker is reset (ClassicUO's UpdatePlayer: DenyWalk(0xFF)).
            {
                if (reader.Dword() != _player.dwUid)
                    break;
                _player.wBody = reader.Word();
                reader.Skip(1);
                _player.wHue = reader.Word();
                _player.bFlags = reader.Byte();
                _player.x = short(reader.Word());
                _player.y = short(reader.Word());
                reader.Skip(2);
                _player.bDir = byte(reader.Byte() & 0x07);
                _player.z = int8(reader.Byte());
                _uiSteps = 0;
                _bWalkSeq = 0;
                RemoveFarMobiles();
                break;
            }
            case 0x21:  // Deny the walk: the player is put back, the walker is reset.
            {
                reader.Skip(1);
                _player.x = short(reader.Word());
                _player.y = short(reader.Word());
                _player.bDir = byte(reader.Byte() & 0x07);
                _player.z = int8(reader.Byte());
                _uiSteps = 0;
                _bWalkSeq = 0;
                RemoveFarMobiles();
                break;
            }
            case 0x22:  // Confirm the walk: the oldest step not confirmed.
            {
                const byte bSeq = reader.Byte();
                _player.bNoto = reader.Byte();
                if ((_uiSteps == 0) || (_aSteps[0].bSeq != bSeq))
                {
                    Desync(vPacket, "the confirmation of a step not requested (sequence " + std::to_string(bSeq) + ")");
                    break;
                }
                _player.x = _aSteps[0].x;
                _player.y = _aSteps[0].y;
                _player.bDir = _aSteps[0].bDir;
                std::copy(_aSteps.begin() + 1, _aSteps.begin() + ptrdiff_t(_uiSteps), _aSteps.begin());
                --_uiSteps;
                RemoveFarMobiles();
                break;
            }
            case 0x77:  // A mobile moves: only one the client knows (ClassicUO's UpdateCharacter).
            {
                const dword dwUid = reader.Dword();
                Mobile* pMobile = nullptr;
                for (Mobile& mobile : _vMobiles)
                {
                    if (mobile.dwUid == dwUid)
                        pMobile = &mobile;
                }
                const word wBody = reader.Word();
                const short x = short(reader.Word());
                const short y = short(reader.Word());
                const int8 z = int8(reader.Byte());
                const byte bDir = reader.Byte();
                const word wHue = reader.Word();
                const byte bFlags = reader.Byte();
                const byte bNoto = reader.Byte();
                if (dwUid == _player.dwUid)
                {
                    _player.wBody = wBody;
                    _player.bFlags = bFlags;
                    _player.bNoto = bNoto;
                }
                else if (pMobile != nullptr)
                {
                    pMobile->wBody = wBody;
                    pMobile->x = x;
                    pMobile->y = y;
                    pMobile->z = z;
                    pMobile->bDir = bDir;
                    pMobile->wHue = wHue;
                    pMobile->bFlags = bFlags;
                    pMobile->bNoto = bNoto;
                    RemoveFarMobiles();
                }
                break;
            }
            case 0x78:
                ReadMobile(vPacket);
                break;
            case 0x1D:  // An object leaves the view.
            {
                const dword dwUid = reader.Dword();
                for (auto it = _vMobiles.begin(); it != _vMobiles.end(); ++it)
                {
                    if (it->dwUid == dwUid)
                    {
                        _vMobiles.erase(it);
                        break;
                    }
                }
                break;
            }
            case 0xC8:  // The view range.
                _bViewRange = reader.Byte();
                RemoveFarMobiles();
                break;
            case 0x82:  // A login error.
                _bLoginError = reader.Byte();
                break;
            case 0xBD:  // The version request.
                _fVersionRequested = true;
                break;
            case 0xA8:  // The list of the servers.
            {
                reader.Skip(1);     // Flags.
                const word wCount = reader.Word();
                for (word i = 0; i < wCount; ++i)
                {
                    ServerEntry entry;
                    entry.wIndex = reader.Word();
                    entry.sName = reader.String(32);
                    reader.Skip(1 + 1);     // Full, time zone.
                    const bool fReversed = (_dwVersion >= kdwReversedServerIP);
                    for (size_t uiByte = 0; uiByte < 4; ++uiByte)
                        entry.abIP[fReversed ? (3 - uiByte) : uiByte] = reader.Byte();
                    _vServers.push_back(entry);
                }
                fCheckEnd = true;
                break;
            }
            case 0x8C:  // The relay to the game server.
            {
                for (byte& b : _relay.abIP)
                    b = reader.Byte();
                _relay.wPort = reader.Word();
                _relay.dwKey = reader.Dword();
                _fRelayed = true;
                break;
            }
            case 0xB9:
                _dwFeatures = (iLength == 5) ? reader.Dword() : reader.Word();
                break;
            case 0xA9:  // The char list, then the start locations, then the flags (LoginScene.ReceiveCharacterList).
            {
                const byte bChars = reader.Byte();
                size_t uiSlots = kuiCharSlots;
                if (_dwVersion >= kdwCharListCount)
                {
                    uiSlots = std::max<size_t>(bChars, kuiCharSlots);
                    const size_t uiHeld = (_dwVersion >= kdwSevenCharSlots) ? 7 :
                        ((_dwVersion >= kdwSixCharSlots) ? 6 : kuiCharSlots);
                    if (uiSlots > uiHeld)
                    {
                        Desync(vPacket, std::to_string(uiSlots) + " chars, the client holds " + std::to_string(uiHeld));
                        break;
                    }
                }
                for (size_t i = 0; i < uiSlots; ++i)
                {
                    _charList.vNames.push_back(reader.String(30));
                    reader.Skip(30);
                }
                const byte bStarts = reader.Byte();
                for (byte i = 0; i < bStarts; ++i)
                {
                    StartLocation start;
                    start.bIndex = reader.Byte();
                    if (_dwVersion >= kdwNewCities)
                    {
                        start.sArea = reader.String(32);
                        start.sName = reader.String(32);
                        reader.Skip(4 * 5 + 4);     // X, y, z, map, cliloc, 0.
                    }
                    else
                    {
                        start.sArea = reader.String(31);
                        start.sName = reader.String(31);
                    }
                    _charList.vStarts.push_back(start);
                }
                // The flags, read by ClassicUO for any version; not by 1.26.0 (0x0048f9d0 reads 5 chars, the start
                //  locations, and no more), the first client that reads them not found: the clients before 2.0.0 read
                //  them if the packet has them (the docs of the protocol, from 2003, give no version).
                if ((_dwVersion >= kdwCharListFlags) || (reader.GetRemaining() > 0))
                    _charList.dwFlags = reader.Dword();
                fCheckEnd = true;
                break;
            }
            default:
                break;
        }
        if (fCheckEnd && (reader.GetRemaining() > 0))
            Desync(vPacket, std::to_string(reader.GetRemaining()) + " bytes not read");
    }
    catch (const std::out_of_range&)
    {
        Desync(vPacket, "the client reads past its end");
    }
}

void CFakeClient::ReadMobile(const std::vector<byte>& vPacket)
{
    // 0x78, as ClassicUO's UpdateObject: the mobile, then its items up to a serial 0. Before 7.0.33.1 an item has a hue
    //  only if its graphic has the flag 0x8000.
    CTestPacketReader reader(vPacket, 3);
    Mobile mobile;
    mobile.dwUid = reader.Dword();
    mobile.wBody = reader.Word();
    mobile.x = short(reader.Word());
    mobile.y = short(reader.Word());
    mobile.z = int8(reader.Byte());
    mobile.bDir = reader.Byte();
    mobile.wHue = reader.Word();
    mobile.bFlags = reader.Byte();
    mobile.bNoto = reader.Byte();
    for (dword dwItem = reader.Dword(); dwItem != 0; dwItem = reader.Dword())
    {
        Equip equip{dwItem, reader.Word(), 0, 0};
        equip.bLayer = reader.Byte();
        if (_dwVersion >= kdwNewMobileIncoming)
        {
            equip.wHue = reader.Word();
        }
        else if (equip.wId & 0x8000)
        {
            equip.wId = word(equip.wId & 0x7FFF);
            equip.wHue = reader.Word();
        }
        mobile.vEquip.push_back(equip);
    }
    if (reader.GetRemaining() > 0)
        Desync(vPacket, std::to_string(reader.GetRemaining()) + " bytes after the last item");

    if (mobile.dwUid == _player.dwUid)
    {
        // The player: not its position (ClassicUO).
        _player.wBody = mobile.wBody;
        _player.wHue = mobile.wHue;
        _player.bFlags = mobile.bFlags;
        _player.bNoto = mobile.bNoto;
        _player.vEquip = std::move(mobile.vEquip);
        return;
    }
    for (Mobile& known : _vMobiles)
    {
        if (known.dwUid == mobile.dwUid)
        {
            known = std::move(mobile);
            return;
        }
    }
    _vMobiles.push_back(std::move(mobile));
}
