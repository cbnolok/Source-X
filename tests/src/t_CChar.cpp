#include <doctest/doctest.h>
#include "../../src/common/sphere_library/CSString.h"
#include "../../src/game/CServer.h"
#include "../../src/game/CServerConfig.h"
#include "../../src/game/chars/CChar.h"
#include "../../src/game/chars/CCharBase.h"
#include "../../src/game/uo_files/uofiles_enums_creid.h"
#include <initializer_list>
#include <string>
#include <vector>

// <FAME.title> and <KARMA.title> of a char: 1 if its fame or karma is in the range of that title, in the [FAME] or [KARMA]
//  table of the scripts. These cases run without scripts: the test sets the table.

namespace
{
    // Without scripts, the char needs a definition.
    CREID_TYPE GetTestCharDef()
    {
        const CResourceID rid(RES_CHARDEF, CREID_MAN);
        if (g_Cfg.m_ResHash.FindKey(rid) == sl::scont_bad_index())
            g_Cfg.m_ResHash.AddSortKey(rid, new CCharBase(CREID_MAN));
        return CREID_MAN;
    }

    // A [FAME] or [KARMA] table for the scope: the line of the ranges, then the title of each range.
    class TitlesTableScope
    {
        CSObjArray<CSString*>& _table;
        std::vector<std::string> _vPrevLines;

    public:
        TitlesTableScope(CSObjArray<CSString*>& table, std::initializer_list<const char*> lines) :
            _table(table)
        {
            for (const CSString* pLine : table)
                _vPrevLines.emplace_back(pLine ? pLine->GetBuffer() : "");
            table.ClearFree();
            size_t i = 0;
            for (const char* ptcLine : lines)
                table.assign_at_grow(i++, new CSString(ptcLine));
        }
        ~TitlesTableScope()
        {
            _table.ClearFree();
            for (size_t i = 0; i < _vPrevLines.size(); ++i)
                _table.assign_at_grow(i, new CSString(_vPrevLines[i].c_str()));
        }

        TitlesTableScope(const TitlesTableScope&) = delete;
        TitlesTableScope& operator=(const TitlesTableScope&) = delete;
    };

    std::string WriteVal(CChar* pChar, const char* ptcKey)
    {
        CSString sVal;
        CHECK_MESSAGE(pChar->r_WriteVal(ptcKey, sVal, &g_Serv), ptcKey);
        return sVal.GetBuffer();
    }
}

TEST_CASE("CChar FAME and KARMA titles with a range that isn't a number")
{
    CChar* pChar = new CChar(GetTestCharDef());

    SUBCASE("KARMA, a lone minus sign")
    {
        const TitlesTableScope karma(g_Cfg.m_Karma,
            {"-10000,-6000,-,2001,6001", "Wicked", "Belligerent", "Neutral", "Kindly", "Goodhearted"});

        pChar->SetKarma(short(-7000));
        CHECK(WriteVal(pChar, "KARMA.WICKED") == "1");
        CHECK(WriteVal(pChar, "KARMA.NEUTRAL") == "0");

        pChar->SetKarma(short(3000));
        CHECK(WriteVal(pChar, "KARMA.KINDLY") == "1");
    }

    SUBCASE("KARMA, a minus sign and a word")
    {
        const TitlesTableScope karma(g_Cfg.m_Karma,
            {"-10000,-6000,-abc,2001,6001", "Wicked", "Belligerent", "Neutral", "Kindly", "Goodhearted"});

        pChar->SetKarma(short(-7000));
        CHECK(WriteVal(pChar, "KARMA.WICKED") == "1");
        CHECK(WriteVal(pChar, "KARMA.NEUTRAL") == "0");
    }

    SUBCASE("FAME, a range too big for a number")
    {
        const TitlesTableScope fame(g_Cfg.m_Fame, {"0,2000,99999999999", "Anonymous", "Known", "Famous"});

        pChar->SetFame(ushort(1000));
        CHECK(WriteVal(pChar, "FAME.ANONYMOUS") == "1");
        CHECK(WriteVal(pChar, "FAME.FAMOUS") == "0");

        pChar->SetFame(ushort(5000));
        CHECK(WriteVal(pChar, "FAME.KNOWN") == "1");
    }

    delete pChar;
}
