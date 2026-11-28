#ifndef _INC_CTESTSCOPES_H
#define _INC_CTESTSCOPES_H

#include "../../../src/common/CPointBase.h"
#include "../../../src/common/CRect.h"
#include <memory>

class CRegionWorld;
class CStartLoc;

// Settings of the server for a test, restored at the end of the scope.

// The server accepts the unencrypted clients (UseNoCrypt=1): the fake clients don't encrypt.
struct CTestNoCryptScope
{
    const bool fPrev;
    CTestNoCryptScope();
    ~CTestNoCryptScope();
};

// These experimental flags (EF_*) are set.
struct CTestExperimentalFlagsScope
{
    const uint uiPrev;
    explicit CTestExperimentalFlagsScope(uint uiFlags);
    ~CTestExperimentalFlagsScope();
};

// A start location at that point, after those of the server (the scripts load none): the index of the list sent to the
//  clients (0xA9) is GetIndex().
class CTestStartLocScope
{
    size_t _uiIndex;
    CStartLoc* _pStart;     // Owned by the list of the server, as those of the scripts.

public:
    CTestStartLocScope(const char* pcArea, const char* pcName, const CPointMap& pt);
    ~CTestStartLocScope();
    CTestStartLocScope(const CTestStartLocScope&) = delete;
    CTestStartLocScope& operator=(const CTestStartLocScope&) = delete;

    size_t GetIndex() const noexcept
    {
        return _uiIndex;
    }
};

// A region over that rectangle of the map (an AREADEF without flags or events), linked to its sectors: the chars can walk
//  only where a region is (CChar::CheckValidMove). The chars it holds (CChar::m_pArea) must be gone at the end of the
//  scope: it's declared before the fake clients.
class CTestRegionScope
{
    std::unique_ptr<CRegionWorld> _pRegion;

public:
    explicit CTestRegionScope(const CRectMap& rect);
    ~CTestRegionScope();
    CTestRegionScope(const CTestRegionScope&) = delete;
    CTestRegionScope& operator=(const CTestRegionScope&) = delete;

    CRegionWorld* Get() const noexcept
    {
        return _pRegion.get();
    }
};

#endif // _INC_CTESTSCOPES_H
