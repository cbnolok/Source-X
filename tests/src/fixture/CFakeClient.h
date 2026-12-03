#ifndef _INC_CFAKECLIENT_H
#define _INC_CFAKECLIENT_H

#include "../../../src/common/sphereproto.h"
#include "../../../src/network/CNetState.h"
#include "../../../src/game/uo_files/uofiles_enums_creid.h"
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class CAccount;
class CChar;
class CClient;
class CTestClientCipher;
struct CPointMap;

// A game client without a socket, for the integration tests (with CTestEngine). It has an account, and once logged in a
//  network state in the list of the clients (it sees the others and they see it) and a player char.
// The packets the server sends to it are kept (GetSent): the network state gives them to it instead of a network
//  thread, after the checks of the network output. The packets it sends (Receive) go through the network input, after
//  the decryption. The packet transactions are off: each packet comes alone.
// It logs in by two ways:
//  - the shortcuts (Login): the state is connected to the game server at the construction, with the version reported;
//    the account logs in and a char is placed by the server's functions, without the packets of the login;
//  - the packets (CFakeClient(version, Unconnected), then ConnectLogin, SelectServer, ConnectGame, CreateChar or
//    PlayChar): it sends what a real client of its version sends, and reads what the server sends as that client reads
//    it. As a real client, it connects to the login server, then to the game server (another connection: another
//    network state). It encrypts what it sends after the seed as a client of its version (Unconnected{true}, with
//    CTestClientCipher: the server needs the keys, CTestCryptKeysScope), or not (the server must accept the unencrypted
//    clients, CTestNoCryptScope).
// Either way it reads the packets the server sends as a client of its version: their lengths (TestClientPacketLength,
//  from ClassicUO's table: a desynchronization otherwise), its player and the mobiles it sees (0x1B, 0x20, 0x21, 0x22,
//  0x77, 0x78, 0x1D). What the client can't read is kept (GetDesyncs).
// It walks as a real client (Walk): the walk sequence, and the delay between the requests (the time of the world moves).
// Its destruction closes the connections, then deletes the account and its chars; the objects scheduled for deletion
//  are destroyed (as at the end of a tick): those the test deleted too.
class CFakeClient final : public CNetStateTestSink
{
public:
    static constexpr dword kdwDefaultVersion = MINCLIVER_TOL;   // 7.0.45.65
    static constexpr const char* kpcPassword = "fixturepass";   // Set by the first login of the account.

    // Connected to the game server, with the version reported: it logs in by the shortcuts (LoginAccount, Login).
    explicit CFakeClient(dword dwReportedVersion = kdwDefaultVersion);
    // A client of that version (in the format of the server's versions: MINCLIVER_*), not connected: it logs in by the
    //  packets, encrypted or not. Its account has that name (a new one), or else one of the fixture.
    struct Unconnected
    {
        bool fEncrypted = false;
        // The game server has the address of the login server: the client keeps its connection (SelectServer,
        //  ConnectGame). Only for the clients checked: 1.26.0 to 1.26.0b.
        bool fSameAddress = false;
    };
    CFakeClient(dword dwVersion, Unconnected unconnected, std::string_view svAccount = {});
    ~CFakeClient() override;

    CFakeClient(const CFakeClient&) = delete;
    CFakeClient& operator=(const CFakeClient&) = delete;

    // The client of the game connection, or null.
    CClient* GetClient() const noexcept;
    CNetState* GetNetState() const noexcept
    {
        return _pState.get();
    }
    CAccount* GetAccount() const noexcept
    {
        return _pAccount;
    }
    CChar* GetChar() const noexcept;
    dword GetVersion() const noexcept
    {
        return _dwVersion;
    }
    // The version as the client writes it (0xBD): with a letter for the patch before 5.0.6.5 ("4.0.11c").
    static std::string GetVersionString(dword dwVersion);

    // ----- The shortcuts.

    // The account logs in, as after the game login (0x91) and before the char selection (CClient::LogIn): the client is
    //  in game mode, with no char.
    void LoginAccount();
    // A new player char of the account enters the world at that point, as after the char creation: it has the stats of
    //  CreateChar, a pack and a bank; it's placed (logged out), then CClient::Setup_Start (@Login, the login messages).
    //  The account logs in first if it isn't. The objects need a UID: call it in a CTestRunModeScope.
    CChar* Login(const CPointMap& pt, CREID_TYPE id = CREID_MAN);

    // ----- The login by the packets. Each step is false if the server didn't answer as the client waits for.

    // A new connection to the login server: the seed (0xEF with the version, from 6.0.4.0 as ClassicUO; the 4 bytes
    //  before) and 0x80 (the account and kpcPassword), read together by the server. The client replies to the version
    //  request (0xBD), if its version knows it (from 1.26.0). True if the server sent the list of the servers (0xA8).
    bool ConnectLogin(const char* pcPassword = kpcPassword);
    // 0xA0 for that entry of the list. True if the server sent the relay (0x8C): the client then leaves the login server,
    //  unless the game server has its address (Unconnected::fSameAddress).
    bool SelectServer(word wIndex = 1);
    // A new connection to the game server: the key of the relay, as the seed, and 0x91 (the key, the account), read
    //  together. On the connection kept (Unconnected::fSameAddress), 0x91 alone, with the game cipher. True if the server
    //  sent the char list (0xA9).
    bool ConnectGame();

    // The new char of CreateChar.
    enum class Race : byte
    {
        Human = 1,
        Elf = 2,
        Gargoyle = 3
    };
    struct CharCreation
    {
        std::string sName = "fixture char";
        bool fFemale = false;
        Race race = Race::Human;
        byte bStartLoc = 0;         // The index in the list of the start locations (0xA9).
        word wSkinHue = 0x03EA;
    };
    // 0x00 (0xF8 from 7.0.16.0, as ClassicUO; 100 bytes before 1.26), then what the client sends on entering the world.
    //  The char, if it entered the world (0x1B).
    CChar* CreateChar(const CharCreation& creation);
    // 0x5D for that slot of the char list, then what the client sends on entering the world.
    CChar* PlayChar(uint uiSlot);
    // The connection to the game server closes (the client quits): the char logs out.
    void Disconnect();

    // What the server sent in the login.
    struct ServerEntry
    {
        word wIndex;
        std::string sName;
        byte abIP[4];           // As the client of its version reads it: 127.0.0.1 is {127, 0, 0, 1}.
    };
    const std::vector<ServerEntry>& GetServerList() const noexcept
    {
        return _vServers;
    }
    struct Relay
    {
        byte abIP[4];           // In the order of the packet.
        word wPort;
        dword dwKey;
    };
    const Relay& GetRelay() const noexcept
    {
        return _relay;
    }
    bool WasVersionRequested() const noexcept   // 0xBD, in the last login.
    {
        return _fVersionRequested;
    }
    byte GetLoginError() const noexcept         // 0x82 (0xFF: none).
    {
        return _bLoginError;
    }
    dword GetFeatures() const noexcept          // 0xB9.
    {
        return _dwFeatures;
    }
    struct StartLocation
    {
        byte bIndex;
        std::string sArea;
        std::string sName;
    };
    struct CharList
    {
        std::vector<std::string> vNames;            // The slots: empty for a free one.
        std::vector<StartLocation> vStarts;
        dword dwFlags = 0;
    };
    const CharList& GetCharList() const noexcept    // 0xA9.
    {
        return _charList;
    }

    // ----- What the client sees.

    struct Equip
    {
        dword dwUid;
        word wId;
        byte bLayer;
        word wHue;
    };
    struct Mobile
    {
        dword dwUid = 0;
        word wBody = 0;
        short x = 0;
        short y = 0;
        int8 z = 0;
        byte bDir = 0;          // As sent: the running flag (0x80) aside from 0x1B.
        word wHue = 0;
        byte bFlags = 0;
        byte bNoto = 0;
        std::vector<Equip> vEquip;  // From 0x78.
    };
    // Its player (0x1B, then 0x20, 0x78, 0x21, 0x22 and the steps it made).
    const Mobile& GetPlayer() const noexcept
    {
        return _player;
    }
    // A mobile it sees (0x78, then 0x77), or null. It forgets it on 0x1D, or farther than its view range (sent with 0xC8,
    //  as the server's answer), as ClassicUO.
    const Mobile* FindMobile(dword dwUid) const noexcept;

    // The packets it couldn't read: their length isn't the one the client of its version reads, or their content
    //  doesn't fill it. A message for each.
    const std::vector<std::string>& GetDesyncs() const noexcept
    {
        return _vDesyncs;
    }

    // ----- Walking.

    enum class WalkResult
    {
        Accepted,   // 0x22 for the request.
        Rejected,   // 0x21.
        NoReply
    };
    // A request to walk in that direction (0x02: a step if the player faces it, else a turn), with the walk sequence and
    //  the fast walk key (0: the server sent none; none before 1.26), after the time a real client waits since its last
    //  request (the time of the world moves): ClassicUO's delays (80 ms after a turn; after a step 400 ms walking, 200 ms
    //  running, half that mounted).
    WalkResult Walk(DIR_TYPE dir, bool fRun = false);
    // The same request at once, faster than a real client.
    WalkResult WalkNow(DIR_TYPE dir, bool fRun = false);
    byte GetWalkSequence() const noexcept
    {
        return _bWalkSeq;
    }
    // The sequence of the next request, wrong for the server: a test of its check.
    void SetWalkSequence(byte bSeq) noexcept
    {
        _bWalkSeq = bSeq;
    }

    // ----- The packets.

    // The client sends these bytes: one or more packets, through the network input (CNetworkInput::processGamePackets),
    //  on its connection (the one to the login server during the login). They are a send of the client (it encrypts its
    //  buffer, then empties it), and the server reads them at once.
    void Receive(const std::vector<byte>& vData);
    // The client sends each of these in a send of its own, and the server reads them all at once: the network joined
    //  them (TCP keeps no boundary between the sends). For a cipher that changes its key after a send (1.26.0b,
    //  CTestClientCrypt.h), the server can then read other bytes than the client sent: no error if they aren't
    //  packets, the test checks what the server did with them.
    void ReceiveMerged(const std::vector<std::vector<byte>>& vSends);
    // The length of that packet, for this client, as the network input reads it: 0 for a packet of variable length (its
    //  length follows the ID), -1 if the server has no handler for it.
    int GetPacketLength(byte bId) const;

    // The client sends these bytes before it's set up, as the network input receives them in a tick: the seed, the
    //  first (encrypted) messages. False if the input refuses them, and the connection is closed.
    bool ReceiveRaw(const std::vector<byte>& vData);

    // The packets the server sent, in order (on both connections).
    const std::vector<std::vector<byte>>& GetSent() const noexcept
    {
        return _vSent;
    }
    size_t CountSent(byte bId) const;
    const std::vector<byte>* FindLastSent(byte bId) const;
    void ClearSent() noexcept
    {
        _vSent.clear();
    }

private:
    struct Step
    {
        byte bSeq;
        short x;
        short y;
        byte bDir;
    };

    void OnPacketSent(PacketSend* pPacket) override;
    CNetState* GetConnection() const noexcept;
    void OpenConnection(std::unique_ptr<CNetState>& pState);
    void CloseConnection(std::unique_ptr<CNetState>& pState);
    bool SentSince(size_t uiFirst, byte bId) const;
    CChar* EnterWorld(size_t uiFirst);
    WalkResult Request(DIR_TYPE dir, bool fRun);

    // The client reads the packet (its length, its content), as ClassicUO.
    void Read(const std::vector<byte>& vPacket);
    void ReadMobile(const std::vector<byte>& vPacket);
    void Desync(const std::vector<byte>& vPacket, const std::string& sWhat);
    void RemoveFarMobiles();

    dword _dwVersion;
    bool _fEncrypted;
    bool _fSameAddress;
    std::unique_ptr<CTestClientCipher> _pCipher;    // Of the connection open, if it encrypts.
    std::unique_ptr<CNetState> _pState;         // The game connection.
    std::unique_ptr<CNetState> _pLoginState;    // The login connection, in the login.
    CAccount* _pAccount;
    std::vector<std::vector<byte>> _vSent;
    std::vector<std::string> _vDesyncs;

    std::vector<ServerEntry> _vServers;
    Relay _relay;
    bool _fRelayed;
    bool _fVersionRequested;
    byte _bLoginError;
    dword _dwFeatures;
    CharList _charList;

    Mobile _player;
    std::vector<Mobile> _vMobiles;
    // The steps sent, not confirmed yet: the first _uiSteps. As ClassicUO's walker: at most MAX_STEP_COUNT, the client
    //  waits for the confirmations beyond.
    static constexpr size_t kuiMaxSteps = 5;
    std::array<Step, kuiMaxSteps> _aSteps;
    size_t _uiSteps;
    byte _bViewRange;
    byte _bWalkSeq;
    int64 _iWalkDelay;              // Before the next request.
};

#endif // _INC_CFAKECLIENT_H
