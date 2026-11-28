// A fake client walks as a real client (0x02, then 0x22 or 0x21), and sees the others come into view (0x78) and move
//  (0x77), in the formats of its version.

#include <doctest/doctest.h>
#include "fixture/CFakeClient.h"
#include "fixture/CTestEngine.h"
#include "fixture/CTestObjects.h"
#include "fixture/CTestScopes.h"
#include "CWorldTestAccess.h"
#include "../../src/game/chars/CChar.h"
#include "../../src/game/clients/CClient.h"
#include "../../src/game/items/CItem.h"
#include "../../src/game/items/CItemContainer.h"
#include "../../src/game/CSector.h"
#include "../../src/game/CServerConfig.h"
#include <ostream>
#include <string>

namespace
{
    constexpr std::string_view kScript = R"(
[ITEMDEF 080]
DEFNAME=i_fixture_wall
TYPE=t_normal
)";

    // An item that refuses the steps onto it (@Step RETURN 1: CChar::CheckLocationEffects).
    constexpr std::string_view kStepScript = R"(
[ITEMDEF 0e21]
DEFNAME=i_fixture_step_refused
TYPE=t_normal
ON=@Step
RETURN 1
)";

    constexpr byte kbNotoInnocent = 1;  // The notoriety of a new player (blue).
    constexpr byte kbLayerPack = 0x15;
    constexpr word kwPackId = 0x0E75;
    constexpr short kiViewRange = 18;   // The view of the classic client.

    std::string Join(const std::vector<std::string>& vLines)
    {
        std::string s;
        for (const std::string& sLine : vLines)
            s += sLine + "\n";
        return s;
    }

    // The chars walk only in a region (CChar::CheckValidMove): one over map 0.
    CRectMap WholeMap()
    {
        return CRectMap(0, 0, CTestEngine::kiMapSize, CTestEngine::kiMapSize, 0);
    }

    // The point of the char, and the one its client sees for its player, are that one.
    void CheckAt(const CFakeClient& client, short x, short y)
    {
        const CPointMap pt = client.GetChar()->GetTopPoint();
        CHECK(pt.m_x == x);
        CHECK(pt.m_y == y);
        CHECK(client.GetPlayer().x == x);
        CHECK(client.GetPlayer().y == y);
    }

    const CFakeClient::Equip* FindEquip(const CFakeClient::Mobile& mobile, byte bLayer)
    {
        for (const CFakeClient::Equip& equip : mobile.vEquip)
        {
            if (equip.bLayer == bLayer)
                return &equip;
        }
        return nullptr;
    }
}

TEST_SUITE("Fixture walking")
{
    TEST_CASE("Walking at the pace of a real client: a turn, then steps walking and running, each accepted")
    {
        CTestRegionScope region(WholeMap());
        CTestRunModeScope run;
        for (const dword dwVersion : {dword(2'00'00'00), CFakeClient::kdwDefaultVersion})
        {
            for (const bool fFastWalkPrevention : {false, true})
            {
                CAPTURE(dwVersion);
                CAPTURE(fFastWalkPrevention);
                CTestExperimentalFlagsScope flags(fFastWalkPrevention ? EF_FastWalkPrevention : 0);
                CFakeClient client(dwVersion);
                CChar* pChar = client.Login(CTestEngine::Point(100, 100));
                CHECK(client.GetPlayer().bDir == byte(pChar->m_dirFace));
                REQUIRE(pChar->m_dirFace != DIR_E);

                // A turn: the char faces east, where it was.
                CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                CHECK(pChar->m_dirFace == DIR_E);
                CheckAt(client, 100, 100);

                CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                CheckAt(client, 101, 100);
                CHECK_FALSE(pChar->IsStatFlag(STATF_FLY));
                CHECK(client.Walk(DIR_E, true) == CFakeClient::WalkResult::Accepted);
                CheckAt(client, 102, 100);
                CHECK(pChar->IsStatFlag(STATF_FLY));     // Running.
                CHECK(client.Walk(DIR_E, true) == CFakeClient::WalkResult::Accepted);
                CheckAt(client, 103, 100);

                CHECK(client.Walk(DIR_NE) == CFakeClient::WalkResult::Accepted);
                CHECK(client.Walk(DIR_NE) == CFakeClient::WalkResult::Accepted);
                CheckAt(client, 104, 99);
                CHECK(client.GetWalkSequence() == 6);
                CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
            }
        }
    }

    TEST_CASE("Walking: a step into a wall is rejected, the char stays; the walk sequence starts again")
    {
        REQUIRE(CTestEngine::LoadScript("t_cfakeclientwalk", kScript));
        CTestRegionScope region(WholeMap());
        CTestRunModeScope run;
        CTestObjects objs;
        CItem* pWall = objs.Keep(CItem::CreateScript(CTestEngine::kidWall));
        REQUIRE(pWall != nullptr);
        REQUIRE(pWall->MoveTo(CTestEngine::Point(101, 100)));

        CFakeClient client;
        client.Login(CTestEngine::Point(100, 100));
        REQUIRE(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Rejected);
        CheckAt(client, 100, 100);
        CHECK(client.GetWalkSequence() == 0);

        // The server waits for the sequence 0 again.
        CHECK(client.Walk(DIR_S) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_S) == CFakeClient::WalkResult::Accepted);
        CheckAt(client, 100, 101);
        CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
    }

    TEST_CASE("Walking: a step refused by @Step into the next sector leaves the char in its sector")
    {
        // The step is made (MoveToChar: the char goes to the sector of the new point), then refused by the item: the
        //  char goes back to its point, and to its sector.
        REQUIRE(CTestEngine::LoadScript("t_cfakeclientwalk_step", kStepScript));
        CTestRegionScope region(WholeMap());
        CTestRunModeScope run;
        CTestObjects objs;
        // The sectors are 64 wide: x 63 is the last column of a sector, x 64 the first of the next one.
        CItem* pItem = objs.Keep(CItem::CreateScript(ITEMID_TYPE(0x0E21)));
        REQUIRE(pItem != nullptr);
        REQUIRE(pItem->MoveTo(CTestEngine::Point(64, 100)));

        CFakeClient client;
        CChar* pChar = client.Login(CTestEngine::Point(63, 100));
        CSector* pSector = pChar->GetTopSector();
        REQUIRE(pSector != nullptr);
        REQUIRE(pSector != CTestEngine::Point(64, 100).GetSector());
        REQUIRE(pSector->IsCharActiveIn(pChar));

        REQUIRE(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);   // The turn.
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Rejected);
        CheckAt(client, 63, 100);
        CHECK(pChar->GetTopSector() == pSector);
        CHECK(pSector->IsCharActiveIn(pChar));
        CHECK_FALSE(CTestEngine::Point(64, 100).GetSector()->IsCharActiveIn(pChar));

        // It walks on from there.
        CHECK(client.Walk(DIR_W) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_W) == CFakeClient::WalkResult::Accepted);
        CheckAt(client, 62, 100);
        CHECK(pSector->IsCharActiveIn(pChar));
        CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
    }

    TEST_CASE("Walking: a request not in the sequence is rejected, then the client starts again from 0")
    {
        CTestRegionScope region(WholeMap());
        CTestRunModeScope run;
        CFakeClient client;
        client.Login(CTestEngine::Point(100, 100));

        // After the login the server waits for the sequence 0.
        client.SetWalkSequence(5);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Rejected);
        CHECK(client.GetChar()->m_dirFace != DIR_E);
        CheckAt(client, 100, 100);
        CHECK(client.GetWalkSequence() == 0);

        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CheckAt(client, 101, 100);
    }

    TEST_CASE("Walking: with the fast walk prevention, a step faster than a real client is rejected, the char stays")
    {
        CTestRegionScope region(WholeMap());
        CTestRunModeScope run;
        CTestExperimentalFlagsScope flags(EF_FastWalkPrevention);
        CFakeClient client, watcher;
        CChar* pChar = client.Login(CTestEngine::Point(100, 100));
        watcher.Login(CTestEngine::Point(105, 100));
        REQUIRE(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        REQUIRE(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CheckAt(client, 101, 100);

        // The step isn't made: the char stays (the client is put back there), the others see it there.
        const size_t uiMoves = watcher.CountSent(0x77);
        CHECK(client.WalkNow(DIR_E) == CFakeClient::WalkResult::Rejected);
        CheckAt(client, 101, 100);
        CHECK(client.GetWalkSequence() == 0);
        CHECK(watcher.CountSent(0x77) == uiMoves);
        const CFakeClient::Mobile* pSeen = watcher.FindMobile(dword(pChar->GetUID()));
        REQUIRE(pSeen != nullptr);
        CHECK(pSeen->x == pChar->GetTopPoint().m_x);

        // At the pace of a real client again, it walks.
        CHECK(client.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
        CheckAt(client, 102, 100);
        CHECK(watcher.CountSent(0x77) == uiMoves + 1);
        pSeen = watcher.FindMobile(dword(pChar->GetUID()));
        REQUIRE(pSeen != nullptr);
        CHECK(pSeen->x == 102);
        CHECK_MESSAGE(client.GetDesyncs().empty(), Join(client.GetDesyncs()));
        CHECK_MESSAGE(watcher.GetDesyncs().empty(), Join(watcher.GetDesyncs()));
    }

    TEST_CASE("Two clients of different versions: each sees the other come into view and move, in its own format")
    {
        // The versions around the format of 0x78 (the hue of each item from 7.0.33.1).
        constexpr dword kdwVersions[] = {2'00'00'00, 7'00'33'00, 7'00'33'01, CFakeClient::kdwDefaultVersion};
        CTestRegionScope region(WholeMap());
        CTestRunModeScope run;
        constexpr short kiY = 100;
        constexpr short kiWatcherX = 100;
        constexpr word kwPackHue = 0x0021;

        for (const dword dwWatcher : kdwVersions)
        {
            for (const dword dwWalker : kdwVersions)
            {
                CAPTURE(dwWatcher);
                CAPTURE(dwWalker);
                CFakeClient watcher(dwWatcher), walker(dwWalker);
                CChar* pWatcher = watcher.Login(CTestEngine::Point(kiWatcherX, kiY));
                // Out of the view, a tile west then east of it.
                const short iStartX = short(kiWatcherX + kiViewRange + 2);
                CChar* pWalker = walker.Login(CTestEngine::Point(iStartX, kiY));
                pWalker->GetPackSafe()->SetHue(HUE_TYPE(kwPackHue));
                CHECK(watcher.FindMobile(dword(pWalker->GetUID())) == nullptr);
                CHECK(walker.FindMobile(dword(pWatcher->GetUID())) == nullptr);

                REQUIRE(walker.Walk(DIR_W) == CFakeClient::WalkResult::Accepted);   // A turn.
                REQUIRE(walker.Walk(DIR_W) == CFakeClient::WalkResult::Accepted);
                CHECK(watcher.FindMobile(dword(pWalker->GetUID())) == nullptr);
                REQUIRE(walker.Walk(DIR_W) == CFakeClient::WalkResult::Accepted);
                CheckAt(walker, short(kiWatcherX + kiViewRange), kiY);

                // In the view: 0x78 to the watcher, with the equipment (the hue of the pack, set by the test).
                const CFakeClient::Mobile* pSeen = watcher.FindMobile(dword(pWalker->GetUID()));
                REQUIRE(pSeen != nullptr);
                CHECK(pSeen->wBody == word(CREID_MAN));
                CHECK(pSeen->x == kiWatcherX + kiViewRange);
                CHECK(pSeen->y == kiY);
                CHECK((pSeen->bDir & 0x07) == DIR_W);
                CHECK(pSeen->bNoto == kbNotoInnocent);
                const CFakeClient::Equip* pPack = FindEquip(*pSeen, kbLayerPack);
                REQUIRE(pPack != nullptr);
                CHECK(pPack->dwUid == dword(pWalker->GetPackSafe()->GetUID()));
                CHECK(pPack->wId == kwPackId);
                CHECK(pPack->wHue == kwPackHue);

                // And the watcher to the walker (as it enters its view), with a pack without hue.
                const CFakeClient::Mobile* pWatched = walker.FindMobile(dword(pWatcher->GetUID()));
                REQUIRE(pWatched != nullptr);
                CHECK(pWatched->x == kiWatcherX);
                CHECK(pWatched->bNoto == kbNotoInnocent);
                const CFakeClient::Equip* pWatcherPack = FindEquip(*pWatched, kbLayerPack);
                REQUIRE(pWatcherPack != nullptr);
                CHECK(pWatcherPack->wId == kwPackId);
                CHECK(pWatcherPack->wHue == 0);

                // A step: 0x77 to the watcher.
                const size_t uiMoves = watcher.CountSent(0x77);
                REQUIRE(walker.Walk(DIR_W, true) == CFakeClient::WalkResult::Accepted);
                CHECK(watcher.CountSent(0x77) == uiMoves + 1);
                pSeen = watcher.FindMobile(dword(pWalker->GetUID()));
                REQUIRE(pSeen != nullptr);
                CHECK(pSeen->x == kiWatcherX + kiViewRange - 1);
                CHECK((pSeen->bDir & 0x07) == DIR_W);
                CHECK((pSeen->bDir & 0x80) != 0);   // Running.

                // Out of the view again: each forgets the other (0x1D, or the distance, as ClassicUO).
                REQUIRE(walker.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                REQUIRE(walker.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                REQUIRE(walker.Walk(DIR_E) == CFakeClient::WalkResult::Accepted);
                CHECK(watcher.FindMobile(dword(pWalker->GetUID())) == nullptr);
                CHECK(walker.FindMobile(dword(pWatcher->GetUID())) == nullptr);

                CHECK_MESSAGE(watcher.GetDesyncs().empty(), Join(watcher.GetDesyncs()));
                CHECK_MESSAGE(walker.GetDesyncs().empty(), Join(walker.GetDesyncs()));
            }
        }
    }
}
