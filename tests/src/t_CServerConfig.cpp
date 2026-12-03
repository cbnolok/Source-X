#include <doctest/doctest.h>
#include "../../src/common/CScript.h"
#include "../../src/game/CServerConfig.h"
#include "../../src/game/CStartLoc.h"
#include <filesystem>
#include <fstream>
#include <ostream>      // To stream a std::string in the doctest messages.
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// The leaks are seen only by LeakSanitizer, in the ASan build (not with MSVC, which doesn't have it).
#if (defined(__SANITIZE_ADDRESS__) || defined(ADDRESS_SANITIZER)) && !defined(MSVC_COMPILER)
    #include <sanitizer/lsan_interface.h>
    #define TEST_LSAN_LEAK_CHECK
#endif

namespace
{
    // The STARTS of the server for the scope: the ones loaded by the test are freed, the previous ones are put back.
    class StartsScope
    {
        std::vector<CStartLoc*> _vPrev;

        static std::vector<CStartLoc*>& Starts() noexcept
        {
            return g_Cfg.m_StartDefs;
        }

    public:
        StartsScope() noexcept
        {
            _vPrev.swap(Starts());
        }
        ~StartsScope() noexcept
        {
            g_Cfg.m_StartDefs.ClearFree();
            Starts().swap(_vPrev);
        }

        StartsScope(const StartsScope&) = delete;
        StartsScope& operator=(const StartsScope&) = delete;
    };

    // A script file for the scope.
    class ScriptFileScope
    {
        std::filesystem::path _path;

    public:
        ScriptFileScope(const char* pcName, std::string_view svText) :
            _path(std::filesystem::temp_directory_path() / pcName)
        {
            std::ofstream file(_path, std::ios::binary | std::ios::trunc);
            file.write(svText.data(), std::streamsize(svText.size()));
        }
        ~ScriptFileScope()
        {
            std::error_code ec;
            std::filesystem::remove(_path, ec);
        }

        ScriptFileScope(const ScriptFileScope&) = delete;
        ScriptFileScope& operator=(const ScriptFileScope&) = delete;

        std::string GetPath() const
        {
            return _path.string();
        }
    };

    // Loads the first section of the file, as the server loads the sections of its scripts.
    void LoadSection(const ScriptFileScope& file)
    {
        CScript script;
        REQUIRE(script.Open(file.GetPath().c_str()));
        REQUIRE(script.FindNextSection());
        CHECK(g_Cfg.LoadResourceSection(&script, false));
        script.Close();
    }
}

TEST_CASE("CServerConfig STARTS with a start rejected")
{
    const StartsScope starts;
    // The STARTS with a cliloc for each start (version 2): area, place, point, cliloc.
    const ScriptFileScope file("sphere_test_starts.scp",
        "[STARTS 2]\n"
        "Yew\n"
        "The Sweet Dreams Inn\n"
        "2440,1100,0\n"
        "xyz\n"                     // Not a number: this start is rejected.
        "Britain\n"
        "The Wayfarer's Inn\n"
        "1495,1629,10\n"
        "1075072\n"
        "[EOF]\n");

#ifdef TEST_LSAN_LEAK_CHECK
    CHECK_MESSAGE(__lsan_do_recoverable_leak_check() == 0, "Leaks before the test.");
#endif

    LoadSection(file);

    REQUIRE(g_Cfg.m_StartDefs.size() == size_t(1));
    const CStartLoc* pStart = g_Cfg.m_StartDefs[0];
    CHECK(std::string(pStart->m_sArea.GetBuffer()) == "Britain");
    CHECK(std::string(pStart->m_sName.GetBuffer()) == "The Wayfarer's Inn");
    CHECK(pStart->iClilocDescription == 1075072);

#ifdef TEST_LSAN_LEAK_CHECK
    // The rejected start is freed.
    CHECK_MESSAGE(__lsan_do_recoverable_leak_check() == 0, "The rejected start leaked.");
#endif
}
