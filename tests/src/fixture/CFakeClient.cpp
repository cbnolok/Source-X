#include "CFakeClient.h"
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
#include <cstdio>
#include <stdexcept>
#include <string>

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
    constexpr dword kdwSeedPacket = 6'00'04'00;         // 0xEF instead of the 4 bytes of the seed (POL's docs: 6.0.5.0).
    constexpr dword kdwFourNumbers = 5'00'06'05;        // The version string has 4 numbers, not a letter for the patch.
    constexpr dword kdwRaceByte = 4'00'11'04;           // 4.0.11d: the race in the race/sex byte of 0x00.
    constexpr dword kdwRaceFromOne = 7'00'00'00;        // The race isn't decremented in that byte (human from 2).
    constexpr dword kdwCreateHS = 7'00'16'00;           // 0xF8 instead of 0x00, with 4 skills.
    constexpr dword kdwGameWindow = 2'00'00'00;         // 0xBF.05 and 0xBF.0B on entering the world.
    constexpr dword kdwClientType = 3'00'00'05;         // 0xBF.0F at the login complete (ClassicUO's CV_306E: 3.0.0e).
    constexpr dword kdwViewRange = 3'00'05'04;          // 0xC8 at the login complete (3.0.5d).
    constexpr dword kdwNewCities = 7'00'13'00;          // 0xA9: the start locations with their point and cliloc.

    constexpr ushort kuiNewCharStat = 25;       // The str, dex and int of the chars of CreateChar.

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

CFakeClient::CFakeClient(dword dwVersion, Unconnected, std::string_view svAccount) :
    _dwVersion(dwVersion), _pAccount(nullptr), _relay{}, _fRelayed(false), _fVersionRequested(false),
    _bLoginError(0xFF), _dwFeatures(0)
{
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
    const std::vector<byte> vLogin = CTestPacket(0x80).String(_pAccount->GetName(), 30).String(pcPassword, 30).Byte(0xFF).Get();
    vData.insert(vData.end(), vLogin.begin(), vLogin.end());
    ReceiveRaw(vData);

    // The client answers the version request (0xBD) with its version, a null-terminated string.
    if (SentSince(uiFirst, 0xBD) && !_pLoginState->isClosing())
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

    // The client closes the login connection, before it connects to the game server.
    CloseConnection(_pLoginState);
    return true;
}

bool CFakeClient::ConnectGame()
{
    if (!_fRelayed || _pLoginState || _pState)
        throw std::logic_error("CFakeClient::ConnectGame: not relayed, or still connected");
    OpenConnection(_pState);
    _charList = CharList{};
    _bLoginError = 0xFF;

    // The key of the relay as the seed (4 bytes, for any version), then 0x91: the key, the account, the password. At
    //  once, as the login.
    const size_t uiFirst = _vSent.size();
    const dword dwKey = _relay.dwKey;
    std::vector<byte> vData{byte(dwKey >> 24), byte(dwKey >> 16), byte(dwKey >> 8), byte(dwKey)};
    const std::vector<byte> vLogin = CTestPacket(0x91)
        .Dword(dwKey)
        .String(_pAccount->GetName(), 30)
        .String(kpcPassword, 30)
        .Get();
    vData.insert(vData.end(), vLogin.begin(), vLogin.end());
    ReceiveRaw(vData);
    if (SentSince(uiFirst, 0xBD) && !_pState->isClosing())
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
        .Dword(kdwClientIP)
        .Word(0).Word(0);       // The shirt and pants hues.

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
    _player = Mobile{};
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

    Packet packet(vData.data(), uint(vData.size()));
    const int iExceptions = CNetTestAccess::GetPacketExceptions(pState);
    const uint uiRemaining = CNetTestAccess::ProcessGamePackets(pState, &packet);
    if (CNetTestAccess::GetPacketExceptions(pState) != iExceptions)
        throw std::runtime_error("CFakeClient::Receive: a packet handler threw an exception (logged)");
    if ((uiRemaining > 0) && !pState->isClosing())
        throw std::invalid_argument("CFakeClient::Receive: the data ends in a packet shorter than its length");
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
                _player.dwUid = reader.Dword();
                reader.Skip(4);
                _player.wBody = reader.Word();
                _player.x = short(reader.Word());
                _player.y = short(reader.Word());
                _player.z = int8(reader.Word());
                _player.bDir = byte(reader.Byte() & 0x07);
                break;
            }
            case 0x20:  // Update the player.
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
                break;
            }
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
                    reader.Skip(1 + 1 + 4);     // Full, time zone, address.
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
                for (byte i = 0; i < bChars; ++i)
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
