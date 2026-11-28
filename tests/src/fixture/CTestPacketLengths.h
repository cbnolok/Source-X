#ifndef _INC_CTESTPACKETLENGTHS_H
#define _INC_CTESTPACKETLENGTHS_H

#include "../../../src/common/common.h"

// The length of a packet the server sends, as a client of that version reads it: the bytes it takes from the stream for
//  that ID. A packet of another length desynchronizes the client. From the table of ClassicUO
//  (src/ClassicUO.Client/Network/PacketsTable.cs), an independent reading of the protocol, with its changes by version;
//  not from the server's code. Before 1.26.0, the table of the 1.25 clients: in client_1.25.34.exe, 1.25.35 and 1.25.36
//  (at 0x004CDB74 in this one: {length, number} for each ID, 0x8000 for a variable length), the same in the three. It
//  ends at 0xB9, and differs from ClassicUO's in 0x00 (100 bytes), 0x02 (3) and 0x93 (98).
// 0xBD isn't known to the clients to 1.26.4: not by the 1.25 ones, as their table shows; by the 1.26 ones as the server
//  takes it (CClientLog.cpp, kLastClientWithoutVersionRequest), no 1.26 client checked.
// The version is a number in the format of the server (major * 1000000 + minor * 10000 + revision * 100 + patch, the
//  letters of the old versions as 1 for 'a'): ClassicUO compares the same four fields.
// -1: a packet of variable length (a word after the ID, the length of the whole packet). 0: no packet of that ID.
int TestClientPacketLength(dword dwVersion, byte bId) noexcept;

#endif // _INC_CTESTPACKETLENGTHS_H
