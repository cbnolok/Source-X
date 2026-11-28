#ifndef _INC_CTESTPACKETLENGTHS_H
#define _INC_CTESTPACKETLENGTHS_H

#include "../../../src/common/common.h"

// The length of a packet the server sends, as a client of that version reads it: the bytes it takes from the stream for
//  that ID. A packet of another length desynchronizes the client. From the table of ClassicUO
//  (src/ClassicUO.Client/Network/PacketsTable.cs), an independent reading of the protocol, with its changes by version;
//  not from the server's code. Then from the tables of the clients themselves, to 7.0.15 (client_<version>.exe: an
//  entry for each ID from 0, {ID, length} and more, 0x8000 for a variable length; the addresses are in
//  CTestPacketLengths.cpp): the last ID each one knows, and the lengths where ClassicUO's versions differ from theirs.
// Before 1.26.0, the table of the 1.25 clients: in client_1.25.34.exe, 1.25.35 and 1.25.36 (at 0x004CDB74 in this one:
//  {length, number} for each ID), the same to 1.25.37g. It ends at 0xB9, and differs from ClassicUO's in 0x00 (100
//  bytes), 0x02 (3) and 0x93 (98). (1.25.0 has a shorter one, to 0xA4, and no 0xA8 and 0xA9: not a client of the
//  fixture.) 0xBD is known from 1.26.0 (0x00496230 there answers it).
// The version is a number in the format of the server (major * 1000000 + minor * 10000 + revision * 100 + patch, the
//  letters of the old versions as 1 for 'a'): ClassicUO compares the same four fields.
// -1: a packet of variable length (a word after the ID, the length of the whole packet). 0: no packet of that ID.
int TestClientPacketLength(dword dwVersion, byte bId) noexcept;

#endif // _INC_CTESTPACKETLENGTHS_H
