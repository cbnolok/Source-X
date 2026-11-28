#ifndef _INC_CTESTPACKETLENGTHS_H
#define _INC_CTESTPACKETLENGTHS_H

#include "../../../src/common/common.h"

// The length of a packet the server sends, as a client of that version reads it: the bytes it takes from the stream for
//  that ID. A packet of another length desynchronizes the client. From the table of ClassicUO
//  (src/ClassicUO.Client/Network/PacketsTable.cs), an independent reading of the protocol, with its changes by version;
//  not from the server's code.
// The version is a number in the format of the server (major * 1000000 + minor * 10000 + revision * 100 + patch, the
//  letters of the old versions as 1 for 'a'): ClassicUO compares the same four fields.
// -1: a packet of variable length (a word after the ID, the length of the whole packet). 0: no packet of that ID.
int TestClientPacketLength(dword dwVersion, byte bId) noexcept;

#endif // _INC_CTESTPACKETLENGTHS_H
