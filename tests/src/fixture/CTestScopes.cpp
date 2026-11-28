#include "CTestScopes.h"
#include "CTestEngine.h"
#include "../../../src/game/CRegion.h"
#include "../../../src/game/CServerConfig.h"
#include "../../../src/game/CStartLoc.h"
#include <algorithm>
#include <stdexcept>

CTestNoCryptScope::CTestNoCryptScope() : fPrev(g_Cfg.m_fUsenocrypt)
{
    g_Cfg.m_fUsenocrypt = true;
}

CTestNoCryptScope::~CTestNoCryptScope()
{
    g_Cfg.m_fUsenocrypt = fPrev;
}

CTestExperimentalFlagsScope::CTestExperimentalFlagsScope(uint uiFlags) : uiPrev(g_Cfg._uiExperimentalFlags)
{
    g_Cfg._uiExperimentalFlags |= uiFlags;
}

CTestExperimentalFlagsScope::~CTestExperimentalFlagsScope()
{
    g_Cfg._uiExperimentalFlags = uiPrev;
}

CTestStartLocScope::CTestStartLocScope(const char* pcArea, const char* pcName, const CPointMap& pt) :
    _uiIndex(g_Cfg.m_StartDefs.size()), _pStart(new CStartLoc(pcArea))
{
    // As a line of [STARTS]: the area, the name, the point.
    _pStart->m_sName = pcName;
    _pStart->m_pt = pt;
    g_Cfg.m_StartDefs.push_back(_pStart);
}

CTestStartLocScope::~CTestStartLocScope()
{
    auto& starts = g_Cfg.m_StartDefs;
    const auto it = std::find(starts.begin(), starts.end(), _pStart);
    if (it != starts.end())
    {
        delete *it;
        starts.erase(it);
    }
}

CTestRegionScope::CTestRegionScope(const CRectMap& rect) :
    _pRegion(std::make_unique<CRegionWorld>(CResourceID(RES_AREA, 0), "fixture region"))
{
    // As an AREADEF of the scripts (CServerConfig::LoadResourceSection): the rectangle, then the sectors linked. It isn't
    //  in the resources of the server (no UID, no DEFNAME).
    CTestEngine::Init();
    if (!_pRegion->AddRegionRect(rect) || !_pRegion->RealizeRegion())
        throw std::runtime_error("CTestRegionScope: the region wasn't linked to the sectors");
}

CTestRegionScope::~CTestRegionScope() = default;     // ~CRegion unlinks it from the sectors.
