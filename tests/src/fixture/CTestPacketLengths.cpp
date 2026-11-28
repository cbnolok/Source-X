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
    constexpr byte kbLast125 = 0xB9;
    constexpr dword kdwLastWithoutVersion = 1'26'04'00;

    // ClassicUO's versions (ClientVersion.cs), in the format of the server.
    constexpr dword kdwCV_500A = 5'00'00'01;     // 5.0.0a
    constexpr dword kdwCV_5090 = 5'00'09'00;
    constexpr dword kdwCV_6013 = 6'00'01'03;
    constexpr dword kdwCV_6017 = 6'00'01'08;     // ClassicUO's CV_6017 is 6.0.1.8.
    constexpr dword kdwCV_60142 = 6'00'14'02;
    constexpr dword kdwCV_7000 = 7'00'00'00;
    constexpr dword kdwCV_7090 = 7'00'09'00;
    constexpr dword kdwCV_70180 = 7'00'18'00;
    constexpr dword kdwCV_706400 = 7'00'64'00;
    constexpr dword kdwCV_7010400 = 7'01'04'00;  // 7.0.104.0: the revision overflows the format, as in the server's.
}

int TestClientPacketLength(dword dwVersion, byte bId) noexcept
{
    if (dwVersion < kdwFirst126)
    {
        switch (bId)
        {
            case 0x00: return 100;
            case 0x02: return 3;
            case 0x93: return 98;
            default:
                if (bId > kbLast125)
                    return 0;
                break;
        }
    }
    if ((bId == 0xBD) && (dwVersion <= kdwLastWithoutVersion))
        return 0;

    // The changes by version, in ClassicUO's order (PacketsTable's constructor): a later one wins.
    int iLength = (bId < 0xFF) ? kiBaseLengths[bId] : 0;
    auto At = [dwVersion](dword dwMin) noexcept {
        return dwVersion >= dwMin;
    };
    switch (bId)
    {
        case 0x0B: iLength = At(kdwCV_500A) ? 0x07 : 0x10A; break;
        case 0x16: iLength = At(kdwCV_500A) ? -1 : 0x01; break;
        case 0x31: iLength = At(kdwCV_500A) ? -1 : 0x01; break;
        case 0xE1: iLength = At(kdwCV_5090) ? -1 : 0x09; break;
        case 0xE3: iLength = At(kdwCV_6013) ? -1 : 0x4D; break;
        case 0xE6: iLength = At(kdwCV_6013) ? 0x05 : -1; break;
        case 0xE7: iLength = At(kdwCV_6013) ? 0x0C : -1; break;
        case 0xE8: iLength = At(kdwCV_6013) ? 0x0D : -1; break;
        case 0xE9: iLength = At(kdwCV_6013) ? 0x4B : -1; break;
        case 0xEA: iLength = At(kdwCV_6013) ? 0x03 : -1; break;
        case 0x08: iLength = At(kdwCV_6017) ? 0x0F : 0x0E; break;
        case 0x25: iLength = At(kdwCV_6017) ? 0x15 : 0x14; break;
        case 0xEE: iLength = At(kdwCV_7000) ? 0x0A : -1; break;     // 0x2000 from 6.0.6.0, overridden by 7.0.0.0.
        case 0xEF: iLength = 0x15; break;                           // Likewise: 0x15 for any version, in the end.
        case 0xF1: iLength = At(kdwCV_7090) ? 0x09 : -1; break;    // 9 from 6.0.6.0, but -1 again below 7.0.9.0.
        case 0xB9: iLength = At(kdwCV_60142) ? 0x05 : 0x03; break;
        case 0x24: iLength = At(kdwCV_7090) ? 0x09 : 0x07; break;
        case 0x99: iLength = At(kdwCV_7090) ? 0x1E : 0x1A; break;
        case 0xBA: iLength = At(kdwCV_7090) ? 0x0A : 0x06; break;
        case 0xF3: iLength = At(kdwCV_7090) ? 0x1A : 0x18; break;
        case 0xF2: iLength = At(kdwCV_7090) ? 0x19 : -1; break;
        case 0x00: iLength = At(kdwCV_70180) ? 0x6A : 0x68; break;
        case 0xFA: if (At(kdwCV_706400)) iLength = 0x01; break;
        case 0xFB: if (At(kdwCV_706400)) iLength = 0x02; break;
        case 0xD5: if (At(kdwCV_7010400)) iLength = 0x09; break;
        case 0xFD: if (At(kdwCV_7010400)) iLength = 0x02; break;
        default: break;
    }
    return iLength;
}
