#include "CTestPacketLengths.h"

namespace
{
    // ClassicUO's base table (PacketsTable._packetsTable), by ID: 0xFF has no entry.
    constexpr short kiBaseLengths[0xFF] = {
        0x68, 0x5, 0x7, -1, 0x2, 0x5, 0x5, 0x7, 0xE, 0x5, 0xB, 0x10A, -1, 0x3, -1, 0x3D, // 00
        0xD7, -1, -1, 0xA, 0x6, 0x9, 0x1, -1, -1, -1, -1, 0x25, -1, 0x5, 0x4, 0x8, // 10
        0x13, 0x8, 0x3, 0x1A, 0x7, 0x14, 0x5, 0x2, 0x5, 0x1, 0x5, 0x2, 0x2, 0x11, 0xF, 0xA, // 20
        0x5, 0x1, 0x2, 0x2, 0xA, 0x28D, -1, 0x8, 0x7, 0x9, -1, -1, -1, 0x2, 0x25, -1, // 30
        0xC9, -1, -1, 0x229, 0x2C9, 0x5, -1, 0xB, 0x49, 0x5D, 0x5, 0x9, -1, -1, 0x6, 0x2, // 40
        -1, -1, -1, 0x2, 0xC, 0x1, 0xB, 0x6E, 0x6A, -1, -1, 0x4, 0x2, 0x49, -1, 0x31, // 50
        0x5, 0x9, 0xF, 0xD, 0x1, 0x4, -1, 0x15, -1, -1, 0x3, 0x9, 0x13, 0x3, 0xE, -1, // 60
        0x1C, -1, 0x5, 0x2, -1, 0x23, 0x10, 0x11, -1, 0x9, -1, 0x2, -1, 0xD, 0x2, -1, // 70
        0x3E, -1, 0x2, 0x27, 0x45, 0x2, -1, -1, 0x42, -1, -1, -1, 0xB, -1, -1, -1, // 80
        0x13, 0x41, -1, 0x63, -1, 0x9, -1, 0x2, -1, 0x1A, -1, 0x102, 0x135, 0x33, -1, -1, // 90
        0x3, 0x9, 0x9, 0x9, 0x95, -1, -1, 0x4, -1, -1, 0x5, -1, -1, -1, -1, 0xD, // A0
        -1, -1, -1, -1, -1, 0x40, 0x9, -1, -1, 0x3, 0x6, 0x9, 0x3, -1, -1, -1, // B0
        0x24, -1, -1, -1, 0x6, 0xCB, 0x1, 0x31, 0x2, 0x6, 0x6, 0x7, -1, 0x1, -1, 0x4E, // C0
        -1, 0x2, 0x19, -1, -1, -1, -1, -1, -1, 0x10C, -1, -1, 0x9, -1, -1, -1, // D0
        -1, -1, 0xA, -1, -1, -1, 0x5, 0xC, 0xD, 0x4B, 0x3, -1, -1, -1, 0xA, 0x15, // E0
        -1, 0x9, 0x19, 0x1A, -1, 0x15, -1, -1, 0x6A, -1, -1, -1, -1, -1, -1, // F0
    };

    // The table of the 1.25 clients (CTestPacketLengths.h).
    constexpr dword kdwFirst126 = 1'26'00'00;

    // The last ID of the table of the clients, from a version on: in the first client of the folder of the clients with
    //  that table, at that address. No change between them in the clients of the folder, but where said.
    struct TableEnd
    {
        dword dwFrom;
        byte bLast;
    };
    constexpr TableEnd kTableEnds[] = {
        {0,          0xB9},     // client_1.25.35.exe (0x004cdb74 in 1.25.36) to 1.25.37g (0x004dd830).
        {1'26'00'00, 0xBF},     // 1.26.0 at 0x00506178.
        {1'26'02'00, 0xC1},     // 1.26.2 at 0x0050d1c0.
        {1'26'03'00, 0xC2},     // 1.26.3 at 0x00507278, to 1.26.4a.
        {1'26'04'02, 0xC3},     // 1.26.4b at 0x0050a388.
        {1'26'04'09, 0xC4},     // 1.26.4i at 0x0050e6e0, to 2.0.0f.
        {2'00'00'07, 0xC6},     // 2.0.0g at 0x00548340.
        {2'00'03'02, 0xC7},     // 2.0.3b at 0x0054b178, to 2.0.4a.
        {2'00'04'03, 0xCC},     // 2.0.4c at 0x00513020.
        {3'00'03'01, 0xD4},     // 3.0.3a at 0x0051e0b0, to 3.0.8q.
        {3'00'08'19, 0xD8},     // 3.0.8s at 0x0057f830, to 4.0.0l.
        {4'00'00'15, 0xD9},     // 4.0.0o at 0x00585bb0.
        {4'00'00'17, 0xDA},     // 4.0.0q at 0x00597ba8.
        {4'00'02'01, 0xDB},     // 4.0.2a at 0x005997f0.
        {4'00'04'20, 0xDC},     // 4.0.4t at 0x00594770, to 4.0.11f (but 4.0.11c1, a build of 4.0.11c, to 0xDD).
        {5'00'00'01, 0xDD},     // 5.0.0a at 0x005a3d48.
        {5'00'02'00, 0xDF},     // 5.0.2 at 0x005b6e30, to 5.0.8.4 (5.0.65 too: 5.0.6.5, by its table).
        {5'00'09'00, 0xE2},     // 5.0.9.0 at 0x005b7e50, to 6.0.1.2.
        {6'00'01'03, 0xED},     // 6.0.1.3 at 0x005b7e50, to 6.0.14.3 (but 6.0.6.0, to 0xF2; 6.0.6.1 again to 0xED).
        {7'00'00'00, 0xF3},     // 7.0.0.0 at 0x006ba2d8.
        {7'00'08'00, 0xF5},     // 7.0.8.0 at 0x006c92d8.
        {7'00'09'00, 0xF7},     // 7.0.9.0 at 0x006ce148, to 7.0.15.1.
    };
    // The tables of the clients from 7.0.16.0 weren't found (their code is packed differently): ClassicUO's alone.
    constexpr dword kdwFirstUnread = 7'00'16'00;

    // The versions where the clients change a length, by their tables, where they differ from ClassicUO's.
    constexpr dword kdwSeasonSound = 1'26'04'09;    // 0xBC: 3 bytes from 1.26.4i, 2 before (the season alone).
    constexpr dword kdwFirstParticle = 2'00'03'02;  // 0xC7: variable in 2.0.3b to 2.0.4a, 49 bytes from 2.0.4c.
    constexpr dword kdwFixedParticle = 2'00'04'03;
    constexpr dword kdwFixedCFD1 = 3'00'04'13;      // 0xCF and 0xD1: variable in 3.0.3a, 78 and 2 bytes in 3.0.4m.
    constexpr dword kdwLongSpy = 4'00'01'01;        // 0xD9: 202 bytes to 4.0.0q, 268 from 4.0.1a.
    constexpr dword kdwNewDamage = 4'00'07'01;      // 0x0B: 7 bytes from 4.0.7a (ClassicUO: 5.0.0a), 266 before.
    constexpr dword kdwVariable1631 = 4'00'10'01;   // 0x16 and 0x31: variable from 4.0.10a (ClassicUO: 5.0.0a).
    constexpr dword kdwItemGrid = 6'00'01'07;       // 0x08 and 0x25: the grid index from 6.0.1.7 (ClassicUO: 6.0.1.8).
    constexpr dword kdwTimeSync = 7'00'04'00;       // 0xF1 and 0xF2: 9 and 25 bytes from 7.0.4.0 (ClassicUO: 7.0.9.0).

    // ClassicUO's versions (ClientVersion.cs), in the format of the server.
    constexpr dword kdwCV_5090 = 5'00'09'00;
    constexpr dword kdwCV_6013 = 6'00'01'03;
    constexpr dword kdwCV_60142 = 6'00'14'02;
    constexpr dword kdwCV_7000 = 7'00'00'00;
    constexpr dword kdwCV_7090 = 7'00'09'00;
    constexpr dword kdwCV_70180 = 7'00'18'00;
    constexpr dword kdwCV_706400 = 7'00'64'00;
    constexpr dword kdwCV_7010400 = 7'01'04'00;  // 7.0.104.0: the revision overflows the format, as in the server's.
}

int TestClientPacketLength(dword dwVersion, byte bId) noexcept
{
    if (dwVersion < kdwFirstUnread)
    {
        byte bLast = 0;
        for (const TableEnd& end : kTableEnds)
        {
            if (dwVersion >= end.dwFrom)
                bLast = end.bLast;
        }
        if (bId > bLast)
            return 0;
    }
    if (dwVersion < kdwFirst126)
    {
        switch (bId)
        {
            case 0x00: return 100;
            case 0x02: return 3;
            case 0x93: return 98;
            default: break;
        }
    }

    // The changes by version, in ClassicUO's order (PacketsTable's constructor): a later one wins.
    int iLength = (bId < 0xFF) ? kiBaseLengths[bId] : 0;
    auto At = [dwVersion](dword dwMin) noexcept {
        return dwVersion >= dwMin;
    };
    switch (bId)
    {
        case 0x0B: iLength = At(kdwNewDamage) ? 0x07 : 0x10A; break;
        case 0x16: iLength = At(kdwVariable1631) ? -1 : 0x01; break;
        case 0x31: iLength = At(kdwVariable1631) ? -1 : 0x01; break;
        case 0xE1: iLength = At(kdwCV_5090) ? -1 : 0x09; break;
        case 0xE3: iLength = At(kdwCV_6013) ? -1 : 0x4D; break;
        case 0xE6: iLength = At(kdwCV_6013) ? 0x05 : -1; break;
        case 0xE7: iLength = At(kdwCV_6013) ? 0x0C : -1; break;
        case 0xE8: iLength = At(kdwCV_6013) ? 0x0D : -1; break;
        case 0xE9: iLength = At(kdwCV_6013) ? 0x4B : -1; break;
        case 0xEA: iLength = At(kdwCV_6013) ? 0x03 : -1; break;
        case 0x08: iLength = At(kdwItemGrid) ? 0x0F : 0x0E; break;
        case 0x25: iLength = At(kdwItemGrid) ? 0x15 : 0x14; break;
        // 0xEE, 0xEF and 0xF0 to 0xF2 have 0x2000 in the tables of 6.0.6.0 and 7.0.0.0 to 7.0.3.1, 0xEE and 0xEF to
        //  7.0.15.1: not a length the clients read (ClassicUO's 0xEE says the same, from 6.0.6.0): ClassicUO's lengths.
        case 0xEE: iLength = At(kdwCV_7000) ? 0x0A : -1; break;     // 0x2000 from 6.0.6.0, overridden by 7.0.0.0.
        case 0xEF: iLength = 0x15; break;                           // Likewise: 0x15 for any version, in the end.
        case 0xF1: iLength = At(kdwTimeSync) ? 0x09 : -1; break;
        case 0xB9: iLength = At(kdwCV_60142) ? 0x05 : 0x03; break;
        case 0x24: iLength = At(kdwCV_7090) ? 0x09 : 0x07; break;
        case 0x99: iLength = At(kdwCV_7090) ? 0x1E : 0x1A; break;
        case 0xBA: iLength = At(kdwCV_7090) ? 0x0A : 0x06; break;
        case 0xF3: iLength = At(kdwCV_7090) ? 0x1A : 0x18; break;
        case 0xF2: iLength = At(kdwTimeSync) ? 0x19 : -1; break;
        case 0x00: iLength = At(kdwCV_70180) ? 0x6A : 0x68; break;
        case 0xFA: if (At(kdwCV_706400)) iLength = 0x01; break;
        case 0xFB: if (At(kdwCV_706400)) iLength = 0x02; break;
        case 0xD5: if (At(kdwCV_7010400)) iLength = 0x09; break;
        case 0xFD: if (At(kdwCV_7010400)) iLength = 0x02; break;
        // Then the tables of the clients.
        case 0xBC: iLength = At(kdwSeasonSound) ? 0x03 : 0x02; break;
        case 0xC7: iLength = (At(kdwFirstParticle) && !At(kdwFixedParticle)) ? -1 : 0x31; break;
        case 0xCF: iLength = At(kdwFixedCFD1) ? 0x4E : -1; break;
        case 0xD1: iLength = At(kdwFixedCFD1) ? 0x02 : -1; break;
        case 0xD9: iLength = At(kdwLongSpy) ? 0x10C : 0xCA; break;
        default: break;
    }
    return iLength;
}
