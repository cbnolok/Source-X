#include "CTestScopes.h"
#include "CTestEngine.h"
#include "../../../src/game/CRegion.h"
#include "../../../src/game/CServer.h"
#include "../../../src/game/CServerConfig.h"
#include "../../../src/game/CStartLoc.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

CTestNoCryptScope::CTestNoCryptScope() : fPrev(g_Cfg.m_fUsenocrypt)
{
    g_Cfg.m_fUsenocrypt = true;
}

CTestNoCryptScope::~CTestNoCryptScope()
{
    g_Cfg.m_fUsenocrypt = fPrev;
}

CTestClientVersionScope::CTestClientVersionScope(const char* pszVersion) : _sPrev(g_Serv.m_sClientVersion.GetBuffer())
{
    _prev.SetClientVerFromOther(g_Serv.m_ClientVersion);
    g_Serv.m_sClientVersion = pszVersion;
    g_Serv.SetCryptVersion();
    if (g_Serv.m_ClientVersion.GetClientVerNumber() == 0)
    {
        g_Serv.m_sClientVersion = _sPrev.c_str();
        g_Serv.m_ClientVersion.SetClientVerFromOther(_prev);
        throw std::runtime_error("CTestClientVersionScope: no keys of the version (CTestCryptKeysScope)");
    }
}

CTestClientVersionScope::~CTestClientVersionScope()
{
    g_Serv.m_sClientVersion = _sPrev.c_str();
    g_Serv.m_ClientVersion.SetClientVerFromOther(_prev);
}

CTestCryptKeysScope::CTestCryptKeysScope() : _vPrev(std::move(CCryptoKeysHolder::get()->client_keys))
{
    std::string sPath = SPHERE_TESTS_SOURCE_DIR "/src/sphereCrypt.ini";
#ifdef _WIN32
    if (sPath[0] == '/')
        sPath = "Z:" + sPath;   // Built by a cross compiler, run by Wine: its drive of the root.
#endif
    std::ifstream file(sPath);
    if (!file)
        throw std::runtime_error("CTestCryptKeysScope: can't read " + sPath);

    // The rows: <version> <key 1> <key 2> <encryption type>, the keys in hexadecimal (with a 0 first, as the scripts
    //  write them). A comment from "//".
    CCryptoKeysHolder* pHolder = CCryptoKeysHolder::get();
    pHolder->client_keys.clear();
    pHolder->addNoCryptKey();       // As LoadKeyTable.
    std::map<std::string, int> types;
    std::string sSection, sLine;
    while (std::getline(file, sLine))
    {
        sLine = sLine.substr(0, sLine.find("//"));
        if (!sLine.empty() && (sLine.back() == '\r'))
            sLine.pop_back();
        std::istringstream line(sLine);
        std::string sFirst;
        if (!(line >> sFirst))
            continue;
        if (sFirst[0] == '[')
        {
            sSection = sLine.substr(sLine.find('[') + 1, sLine.find(']') - sLine.find('[') - 1);
            continue;
        }
        if (sSection == "DEFNAME ENC_TYPE")
        {
            int iValue = 0;
            if (line >> iValue)
                types[sFirst] = iValue;
        }
        else if (sSection == "SPHERECRYPT")
        {
            std::string sKey1, sKey2, sType;
            if (!(line >> sKey1 >> sKey2 >> sType) || (types.find(sType) == types.end()))
                throw std::runtime_error("CTestCryptKeysScope: a row not understood: " + sLine);
            pHolder->client_keys.push_back({dword(std::strtoul(sFirst.c_str(), nullptr, 10)),
                dword(std::strtoul(sKey1.c_str(), nullptr, 16)), dword(std::strtoul(sKey2.c_str(), nullptr, 16)),
                ENCRYPTION_TYPE(types[sType])});
        }
    }
    if (pHolder->client_keys.size() < 2)
        throw std::runtime_error("CTestCryptKeysScope: no keys in " + sPath);
}

CTestCryptKeysScope::~CTestCryptKeysScope()
{
    CCryptoKeysHolder::get()->client_keys = std::move(_vPrev);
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
