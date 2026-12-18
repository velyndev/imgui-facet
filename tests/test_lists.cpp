// Behaviour of the lists family (facet/widgets/lists.h).
//
// One test case per behaviour of an implemented widget; docs/writing-a-widget.md describes the
// pattern. The API checks are in tests/test_api_lists.cpp. Popup levels are read inside the frame
// (the popup host answers only there), so the ui code of a test records them in a PopupProbe.

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <facet/facet.h>

#include "core/core_internal.h"
#include "internal/focus.h"
#include "internal/list_view.h"
#include "internal/popup_host.h"
#include "internal/scope_stack.h"
#include "internal/scroll.h"
#include "support/session.h"
#include "widgets/lists/list_parts.h"

namespace
{

namespace fi = facet::internal;

const facet::ChoiceItem kFruit[] = {
    {.label = "Apple"},
    {.label = "Banana"},
    {.label = "Cherry", .disabled = true},
    {.label = "Date"},
    {.label = "Elderberry"},
};

const facet::ChoiceItem kGrouped[] = {
    {.label = "Option 1", .group = "Group 1"},
    {.label = "Option 2", .group = "Group 1"},
    {.label = "Option 3", .group = "Group 2"},
};

// The open list of a dropdown-like widget as the last frame left it.
struct PopupProbe
{
    ImGuiID level = 0;
    bool open = false;
    ImRect rect;
    fi::PopupSide side = fi::PopupSide::Below;
    std::string query;

    // Call right after the widget `label`, inside the ui code.
    void Record(const char* label)
    {
        level = fi::ListsLevelId(ImGui::GetID(label));
        open = fi::IsPopupLevelOpen(level);
        rect = fi::PopupLevelRect(level);
        side = fi::PopupLevelSide(level);
        query = fi::ListsPopupQuery(level);
    }

    // The center of row `row` of an open list without a filter field: the popup padding, the area
    // padding, then the rows.
    ImVec2 Row(int row, facet::ControlSize size = facet::ControlSize::Regular) const
    {
        const float pad = facet::Px(facet::T().spacing.xs) + fi::FocusRingOutset();
        const float height = fi::ListRowHeight(size);
        return ImVec2(rect.GetCenter().x, rect.Min.y + pad + height * (static_cast<float>(row) + 0.5f));
    }
};

// Motion off for the frame-by-frame checks: popups appear at once and fills do not tween, so two
// frames differ only when something moved or changed. Restores the light theme.
struct ListsMotionOff
{
    ListsMotionOff()
    {
        facet::SetFollowSystemMotion(false);
        facet::Theme theme = facet::Theme::Light();
        theme.motion.reduceMotion = true;
        facet::SetTheme(theme, false);
    }
    ~ListsMotionOff() { facet::SetTheme(facet::Theme::Light(), false); }
    ListsMotionOff(const ListsMotionOff&) = delete;
    ListsMotionOff& operator=(const ListsMotionOff&) = delete;
};

// After a change whose frame has just run, runs `more` frames and returns the first of all these
// frames (counted from the frames in `earlier`, then the frame of the change) whose picture differs
// from the last one, or -1 when every frame drew the settled picture. Keys are released before the
// check: a held key repeats, and a held Enter shows the pressed look of the field.
int FirstUnsettledFrame(facet::test::Session& session, int more = 12, std::vector<std::uint64_t> earlier = {})
{
    std::vector<std::uint64_t> seen = std::move(earlier);
    seen.push_back(session.FrameHash());
    for (int i = 0; i < more; ++i)
    {
        session.Frame();
        seen.push_back(session.FrameHash());
    }
    for (int i = 0; i < static_cast<int>(seen.size()); ++i)
        if (seen[static_cast<std::size_t>(i)] != seen.back())
            return i;
    return -1;
}

// Whether popup level `level` was drawn in the latest frame. Dear ImGui hides a popup window on the
// frame it opens again, while it measures it, so the first frame of an opening draws no list.
bool LevelDrawn(ImGuiID level)
{
    char name[32];
    std::snprintf(name, sizeof(name), "##Popup_%08x", level);  // Dear ImGui's popup window
    const ImGuiWindow* window = ImGui::FindWindowByName(name);
    return window != nullptr && window->Active && !window->Hidden;
}

// A place for the pointer where no widget of these tests is.
constexpr ImVec2 kPointerAway{790.0f, 590.0f};

// Generated labels for the getter overloads: "Option <n>", formatted into one static buffer.
bool NumberedOption(void*, int index, facet::ChoiceItem* out)
{
    static char text[32];
    std::snprintf(text, sizeof(text), "Option %d", index + 1);
    out->label = text;
    return true;
}

// The same, counting the calls in *user.
bool CountedOption(void* user, int index, facet::ChoiceItem* out)
{
    ++*static_cast<int*>(user);
    return NumberedOption(nullptr, index, out);
}

} // namespace

// ---- Dropdown ---------------------------------------------------------------------------------

TEST_CASE("A dropdown opens on a click and a click on a row chooses it and closes the list")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    int writes = 0;
    bool edited = false;
    PopupProbe popup;
    session.SetUi([&] {
        if (facet::Dropdown("Fruit", &index, kFruit))
            ++writes;
        edited = edited || ImGui::IsItemEdited();
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("fruit"));
    REQUIRE(popup.open);
    CHECK(popup.rect.Min.y >= session.ItemRect("fruit").Max.y);
    CHECK(popup.rect.GetWidth() >= session.ItemRect("fruit").GetWidth() * 0.5f);
    session.Click(popup.Row(3));
    CHECK(index == 3);
    CHECK(writes == 1);
    CHECK(edited);
    CHECK_FALSE(popup.open);
    // A click on the disabled row writes nothing and keeps the list open.
    session.Click(session.ItemCenter("fruit"));
    session.Click(popup.Row(2));
    CHECK(index == 3);
    CHECK(writes == 1);
    CHECK(popup.open);
    // A click on the field of an open list closes it without writing.
    session.Click(session.ItemCenter("fruit"));
    CHECK_FALSE(popup.open);
    CHECK(index == 3);
}

TEST_CASE("A focused dropdown opens with Space, Enter and Down, and the arrows skip disabled items")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 1;
    int writes = 0;
    PopupProbe popup;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        if (facet::Dropdown("Fruit", &index, kFruit))
            ++writes;
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    REQUIRE(ImGui::GetFocusID() == session.ItemId("fruit"));

    for (const ImGuiKey key : {ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_DownArrow})
    {
        CAPTURE(static_cast<int>(key));
        session.KeyPress(key);
        CHECK(popup.open);
        // The field keeps the keyboard focus while its list is open.
        CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));
        session.KeyPress(ImGuiKey_Escape);
        CHECK_FALSE(popup.open);
        CHECK(index == 1);
    }
    CHECK(writes == 0);

    // Down from Banana passes the disabled Cherry; Enter chooses Date and closes.
    session.KeyPress(ImGuiKey_Space);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 3);
    CHECK(writes == 1);
    CHECK_FALSE(popup.open);
    CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));

    // Up twice from Date: Banana (Cherry skipped), then Apple; Space chooses.
    session.KeyPress(ImGuiKey_Enter);
    session.KeyPress(ImGuiKey_UpArrow);
    session.KeyPress(ImGuiKey_UpArrow);
    session.KeyPress(ImGuiKey_Space);
    CHECK(index == 0);
    CHECK(writes == 2);
    // End jumps to the last enabled item, Home to the first.
    session.KeyPress(ImGuiKey_Enter);
    session.KeyPress(ImGuiKey_End);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 4);
    session.KeyPress(ImGuiKey_Enter);
    session.KeyPress(ImGuiKey_Home);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(index == 0);
}

TEST_CASE("Typing on a closed dropdown jumps to the next matching item and cycles")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const char* const labels[] = {"Alpha", "Bravo", "Beta", "Charlie"};
    int index = 0;
    int writes = 0;
    PopupProbe popup;
    session.SetUi([&] {
        if (facet::Dropdown("Name", &index, labels))
            ++writes;
        session.Track("name");
        popup.Record("Name");
    });
    session.Frame();
    session.Click(session.ItemCenter("name"));
    session.KeyPress(ImGuiKey_Escape);  // focused, list closed
    REQUIRE(ImGui::GetFocusID() == session.ItemId("name"));
    session.Type("b");
    session.Frame();
    CHECK(index == 1);
    session.Type("b");
    session.Frame();
    CHECK(index == 2);
    CHECK(writes == 2);
    CHECK_FALSE(popup.open);
}

TEST_CASE("Typing in an open dropdown list moves the active row without choosing")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const char* const labels[] = {"Alpha", "Bravo", "Charlie", "Delta"};
    int index = 0;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Name", &index, labels);
        session.Track("name");
        popup.Record("Name");
    });
    session.Frame();
    session.Click(session.ItemCenter("name"));
    REQUIRE(popup.open);
    session.Type("c");
    session.Frame();
    CHECK(index == 0);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 2);
}

TEST_CASE("A searchable dropdown filters with the fuzzy matcher and Enter takes the best match")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = -1;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Fruit", &index, kFruit, {.searchable = true});
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("fruit"));
    session.Frames(2);
    REQUIRE(popup.open);
    session.Type("eld");
    session.Frame();
    CHECK(popup.query == "eld");
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 4);
    CHECK_FALSE(popup.open);
    CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));

    // Escape in the filter closes the list without writing; the next opening starts unfiltered.
    session.Click(session.ItemCenter("fruit"));
    session.Frames(2);
    session.Type("ban");
    session.Frame();
    session.KeyPress(ImGuiKey_Escape);
    CHECK_FALSE(popup.open);
    CHECK(index == 4);
    CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(2);
    CHECK(popup.open);
    CHECK(popup.query.empty());
}

TEST_CASE("A searchable dropdown draws its settled picture from the frame it opens and the frame its filter changes")
{
    ListsMotionOff motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 1;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Fruit", &index, kFruit, {.searchable = true});
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    // Open once by click so the level has been measured, close with Escape (the focus stays on the
    // field), and move the pointer away.
    session.Click(session.ItemCenter("fruit"));
    session.Frames(2);
    session.KeyPress(ImGuiKey_Escape);
    session.MouseMove(kPointerAway);
    session.Frames(2);
    REQUIRE_FALSE(popup.open);

    // Down opens the list. Its frame draws no list yet (see LevelDrawn); from the next frame on
    // every frame draws the settled picture. (Enter would open it too, but Dear ImGui then shows the
    // field hovered for NAV_ACTIVATE_HIGHLIGHT_TIMER, 0.1 seconds, as after any key activation.)
    session.KeyDown(ImGuiKey_DownArrow);
    CHECK_FALSE(LevelDrawn(popup.level));
    session.KeyUp(ImGuiKey_DownArrow);
    CHECK(LevelDrawn(popup.level));
    CHECK(FirstUnsettledFrame(session) == -1);
    REQUIRE(popup.open);
    session.Frames(2);
    for (const char* typed : {"e", "l", "d"})
    {
        CAPTURE(typed);
        session.Type(typed);
        CHECK(FirstUnsettledFrame(session) == -1);
    }
    session.KeyDown(ImGuiKey_Backspace);
    const std::uint64_t erased = session.FrameHash();
    session.KeyUp(ImGuiKey_Backspace);
    CHECK(FirstUnsettledFrame(session, 12, {erased}) == -1);
}

namespace
{

// Accounts with a login as their detail, in two groups.
const facet::ChoiceItem kAccounts[] = {
    {.label = "Account 1", .detail = "login-k1", .group = "Team North"},
    {.label = "Kestrel", .detail = "login-z2", .group = "Team North"},
    {.label = "Account 3", .detail = "login-z3", .group = "Team South"},
    {.label = "Account 4", .detail = "login-z4", .group = "Team South"},
};

// The display rows of `items` for `query`: item indices, and -1 - index for a header.
std::vector<int> RowsFor(std::span<const facet::ChoiceItem> items, const char* query, bool groups, bool detail,
                         bool group)
{
    fi::ListsRows rows;
    fi::ListsRowsDesc desc;
    desc.query = query;
    desc.groups = groups;
    desc.matchDetail = detail;
    desc.matchGroup = group;
    fi::BuildListsRows(&rows, fi::ListsSourceOf(items), desc);
    return std::vector<int>(rows.rows.begin(), rows.rows.end());
}

} // namespace

TEST_CASE("The list filter matches detail and group text only when asked, ranked below label matches")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    // "k" matches the label "Kestrel" and the detail "login-k1" of Account 1.
    CHECK(RowsFor(kAccounts, "k", false, false, false) == std::vector<int>{1});
    CHECK(RowsFor(kAccounts, "k", false, true, false) == std::vector<int>{1, 0});
    // With headers the item order and the headers stay; inside a run the label match comes first.
    CHECK(RowsFor(kAccounts, "k", true, false, false) == std::vector<int>{-2, 1});
    CHECK(RowsFor(kAccounts, "k", true, true, true) == std::vector<int>{-2, 1, 0});
    // A group name keeps every item of the group, under its header.
    CHECK(RowsFor(kAccounts, "south", true, false, false).empty());
    CHECK(RowsFor(kAccounts, "south", true, false, true) == std::vector<int>{-3, 2, 3});
    // The detail alone does not match the group, and the group alone does not match the detail.
    CHECK(RowsFor(kAccounts, "south", true, true, false).empty());
    CHECK(RowsFor(kAccounts, "z3", true, false, true).empty());
    CHECK(RowsFor(kAccounts, "z3", true, true, false) == std::vector<int>{-3, 2});
    // Without a query every item shows, as before.
    CHECK(RowsFor(kAccounts, "", true, true, true) == std::vector<int>{-1, 0, 1, -3, 2, 3});
}

TEST_CASE("A searchable dropdown finds an item by its detail or group only with matchDetailAndGroup")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int plain = -1;
    int wide = -1;
    PopupProbe plainPopup;
    PopupProbe widePopup;
    session.SetUi([&] {
        facet::Dropdown("Plain", &plain, kAccounts, {.searchable = true});
        session.Track("plain");
        plainPopup.Record("Plain");
        facet::Dropdown("Wide", &wide, kAccounts, {.searchable = true, .matchDetailAndGroup = true});
        session.Track("wide");
        widePopup.Record("Wide");
    });
    session.Frame();
    // By default the login matches nothing, and Enter chooses nothing.
    session.Click(session.ItemCenter("plain"));
    session.Frames(2);
    REQUIRE(plainPopup.open);
    session.Type("z3");
    session.Frame();
    session.KeyPress(ImGuiKey_Enter);
    CHECK(plain == -1);
    session.KeyPress(ImGuiKey_Escape);
    REQUIRE_FALSE(plainPopup.open);

    // With the option the login finds Account 3.
    session.Click(session.ItemCenter("wide"));
    session.Frames(2);
    REQUIRE(widePopup.open);
    session.Type("z3");
    session.Frame();
    session.KeyPress(ImGuiKey_Enter);
    CHECK(wide == 2);
    CHECK_FALSE(widePopup.open);
    // A group name keeps the group; the first of its items is active.
    session.Click(session.ItemCenter("wide"));
    session.Frames(2);
    session.Type("south");
    session.Frame();
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(wide == 3);
    // A label match still ranks first: "k" puts Kestrel before Account 1 (found by its login).
    session.Click(session.ItemCenter("wide"));
    session.Frames(2);
    session.Type("k");
    session.Frame();
    session.KeyPress(ImGuiKey_Enter);
    CHECK(wide == 1);
}

TEST_CASE("A dropdown matching details draws its settled picture from the frame the filter changes")
{
    ListsMotionOff motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Accounts", &index, kAccounts, {.searchable = true, .matchDetailAndGroup = true});
        session.Track("accounts");
        popup.Record("Accounts");
    });
    session.Frame();
    session.Click(session.ItemCenter("accounts"));
    session.MouseMove(kPointerAway);
    session.Frames(3);
    REQUIRE(popup.open);
    // "k" (a label and a detail match), "login" (details only), "north" (a group), "x" (nothing),
    // and back: rows, headers and the empty state come and go.
    for (const char* typed : {"k", "login", "north", "x"})
    {
        CAPTURE(typed);
        session.KeyPress(ImGuiKey_A | ImGuiMod_Ctrl);
        session.Type(typed);
        CHECK(FirstUnsettledFrame(session) == -1);
    }
    session.KeyDown(ImGuiKey_Backspace);
    const std::uint64_t erased = session.FrameHash();
    session.KeyUp(ImGuiKey_Backspace);
    CHECK(FirstUnsettledFrame(session, 12, {erased}) == -1);
}

TEST_CASE("A read-only or disabled dropdown does not open and never writes")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    PopupProbe readOnly;
    PopupProbe disabled;
    session.SetUi([&] {
        facet::Dropdown("Read only", &index, kFruit, {.readOnly = true});
        session.Track("readonly");
        readOnly.Record("Read only");
        ImGui::BeginDisabled();
        facet::Dropdown("Disabled", &index, kFruit);
        session.Track("disabled");
        disabled.Record("Disabled");
        ImGui::EndDisabled();
    });
    session.Frame();
    session.Click(session.ItemCenter("readonly"));
    CHECK_FALSE(readOnly.open);
    session.Type("d");
    session.KeyPress(ImGuiKey_DownArrow);
    session.Click(session.ItemCenter("disabled"));
    CHECK_FALSE(disabled.open);
    CHECK(index == 0);
}

TEST_CASE("A dropdown list flips above the field when there is no room below")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    PopupProbe popup;
    session.SetUi([&] {
        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - facet::Px(60.0f));
        facet::Dropdown("Low", &index, kFruit);
        session.Track("low");
        popup.Record("Low");
    });
    session.Frame();
    session.Click(session.ItemCenter("low"));
    session.Frame();
    REQUIRE(popup.open);
    CHECK(popup.side == fi::PopupSide::Above);
    CHECK(popup.rect.Max.y <= session.ItemRect("low").Min.y);
}

TEST_CASE("A dropdown list follows its field when the field moves")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    float offset = 0.0f;
    PopupProbe popup;
    session.SetUi([&] {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + offset);
        facet::Dropdown("Moving", &index, kFruit);
        session.Track("moving");
        popup.Record("Moving");
    });
    session.Frame();
    session.Click(session.ItemCenter("moving"));
    session.Frame();
    REQUIRE(popup.open);
    const float before = popup.rect.Min.y;
    offset = 40.0f;
    session.Frames(2);
    REQUIRE(popup.open);
    CHECK(popup.rect.Min.y == doctest::Approx(before + 40.0f));
}

TEST_CASE("A dropdown over ten thousand items reveals the chosen row and calls the getter for few rows")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 7400;
    int calls = 0;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Long", &index, 10000, &CountedOption, &calls);
        session.Track("long");
        popup.Record("Long");
    });
    session.Frame();
    session.Click(session.ItemCenter("long"));
    session.Frames(2);
    REQUIRE(popup.open);
    // Steady frames with the list open ask only for the rows shown.
    calls = 0;
    session.Frame();
    CHECK(calls < 100);
    // The active row starts on the chosen item: Down and Enter take the next one.
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 7401);
    // The chosen row is in view when the list opens: a click in the middle of the list lands near it.
    session.Click(session.ItemCenter("long"));
    session.Frames(2);
    REQUIRE(popup.open);
    session.Click(popup.Row(0));
    CHECK(index > 7300);
    CHECK(index < 7500);
}

TEST_CASE("A dropdown shows group headers that cannot be chosen")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = -1;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Grouped", &index, kGrouped);
        session.Track("grouped");
        popup.Record("Grouped");
    });
    session.Frame();
    session.Click(session.ItemCenter("grouped"));
    session.Frame();
    // Rows: header 1, Option 1, Option 2, header 2, Option 3.
    session.Click(popup.Row(0));
    CHECK(index == -1);
    CHECK(popup.open);
    session.Click(popup.Row(4));
    CHECK(index == 2);
    // From no choice, the active row starts on the first item, past the header.
    index = -1;
    session.Click(session.ItemCenter("grouped"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 0);
}

TEST_CASE("A dropdown whose items are loading or failed keeps its value and shows no rows")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 1;
    facet::DataState state = facet::DataState::Loading;
    PopupProbe popup;
    session.SetUi([&] {
        facet::Dropdown("Remote", &index, kFruit, {.state = state});
        session.Track("remote");
        popup.Record("Remote");
    });
    session.Frame();
    session.Click(session.ItemCenter("remote"));
    session.Frame();
    REQUIRE(popup.open);
    session.Click(popup.Row(0));
    session.KeyPress(ImGuiKey_Escape);
    CHECK(index == 1);
    state = facet::DataState::Error;
    session.Click(session.ItemCenter("remote"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 1);
}

TEST_CASE("A mixed dropdown writes the item chosen, also the one it already held")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    int writes = 0;
    PopupProbe popup;
    session.SetUi([&] {
        if (facet::Dropdown("Mixed", &index, kFruit, {.mixed = true}))
            ++writes;
        session.Track("mixed");
        popup.Record("Mixed");
    });
    session.Frame();
    session.Click(session.ItemCenter("mixed"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK(index == 0);
    CHECK(writes == 1);
    CHECK_FALSE(popup.open);
}

TEST_CASE("A dropdown outside a frame or with a null index gives the neutral result")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 2;
    CHECK_FALSE(facet::Dropdown("outside", &index, kFruit));
    PopupProbe popup;
    session.SetUi([&] {
        CHECK_FALSE(facet::Dropdown("Null", nullptr, kFruit));
        session.Track("null");
        popup.Record("Null");
    });
    session.Frame();
    session.Click(session.ItemCenter("null"));
    CHECK_FALSE(popup.open);
    CHECK(index == 2);
}

// ---- ListBox and SelectableList ----------------------------------------------------------------

namespace
{

// The center of row `row` of a framed list `rect` (the tracked widget, without a message line)
// showing `visibleRows` rows.
ImVec2 BoxRowCenter(const ImRect& rect, int visibleRows, int row, facet::ControlSize size = facet::ControlSize::Regular)
{
    const float height = fi::ListRowHeight(size);
    const float top = rect.Max.y - fi::FocusRingOutset() - height * static_cast<float>(visibleRows);
    return ImVec2(rect.GetCenter().x, top + height * (static_cast<float>(row) + 0.5f));
}

} // namespace

TEST_CASE("A list box chooses the clicked row, skips disabled rows and group headers")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    int grouped = -1;
    int writes = 0;
    session.SetUi([&] {
        if (facet::ListBox("Fruit", &index, kFruit, {.visibleRows = 5}))
            ++writes;
        session.Track("fruit");
        facet::ListBox("Grouped", &grouped, kGrouped, {.visibleRows = 5});
        session.Track("grouped");
    });
    session.Frame();
    session.Click(BoxRowCenter(session.ItemRect("fruit"), 5, 3));
    CHECK(index == 3);
    CHECK(writes == 1);
    session.Click(BoxRowCenter(session.ItemRect("fruit"), 5, 2));
    CHECK(index == 3);
    // Rows: header 1, Option 1, Option 2, header 2, Option 3.
    session.Click(BoxRowCenter(session.ItemRect("grouped"), 5, 0));
    CHECK(grouped == -1);
    session.Click(BoxRowCenter(session.ItemRect("grouped"), 5, 4));
    CHECK(grouped == 2);
    // The arrows skip the header between the groups.
    session.KeyPress(ImGuiKey_UpArrow);
    CHECK(grouped == 1);
}

TEST_CASE("A list box is one Tab stop whose arrows, Home, End and typing move the choice")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const char* const labels[] = {"Alpha", "Bravo", "Charlie", "Delta", "Echo"};
    int index = 1;
    int writes = 0;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        if (facet::ListBox("Names", &index, labels, {.visibleRows = 3}))
            ++writes;
        ImGui::Button("after");
        session.Track("after");
    });
    session.Frame();
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_DownArrow);
    CHECK(index == 2);
    session.KeyPress(ImGuiKey_End);
    CHECK(index == 4);
    session.KeyPress(ImGuiKey_Home);
    CHECK(index == 0);
    session.Type("d");
    session.Frame();
    CHECK(index == 3);
    CHECK(writes == 4);
    // One Tab leaves the list.
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("after"));
}

TEST_CASE("A read-only list box moves the focus but never writes")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 1;
    session.SetUi([&] {
        facet::ListBox("Fruit", &index, kFruit, {.visibleRows = 5, .readOnly = true});
        session.Track("fruit");
    });
    session.Frame();
    session.Click(BoxRowCenter(session.ItemRect("fruit"), 5, 3));
    session.KeyPress(ImGuiKey_DownArrow);
    CHECK(index == 1);
}

TEST_CASE("A list box keeps its height and shows the loading, error and empty states")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 0;
    facet::DataState state = facet::DataState::Ready;
    std::span<const facet::ChoiceItem> items = kFruit;
    float readyHeight = 0.0f;
    bool result = false;
    session.SetUi([&] {
        result = facet::ListBox("Remote", &index, items, {.visibleRows = 3, .state = state});
        session.Track("remote");
    });
    session.Frame();
    readyHeight = session.ItemRect("remote").GetHeight();
    for (const facet::DataState s : {facet::DataState::Loading, facet::DataState::Error})
    {
        state = s;
        session.Frame();
        CHECK(session.ItemRect("remote").GetHeight() == doctest::Approx(readyHeight));
        session.Click(BoxRowCenter(session.ItemRect("remote"), 3, 1));
        CHECK(index == 0);
        CHECK_FALSE(result);
    }
    state = facet::DataState::Ready;
    items = {};
    session.Frame();
    CHECK(session.ItemRect("remote").GetHeight() == doctest::Approx(readyHeight));
}

TEST_CASE("A list box over a long getter list asks only for the rows shown")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 5000;
    int calls = 0;
    session.SetUi([&] {
        facet::ListBox("Long", &index, 100000, &CountedOption, &calls, {.visibleRows = 6});
        session.Track("long");
    });
    session.Frames(2);
    calls = 0;
    session.Frame();
    CHECK(calls < 200);
}

TEST_CASE("A selectable list selects by click, Ctrl and Shift click, leaving disabled rows out")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImGuiSelectionBasicStorage selection;
    int changes = 0;
    session.SetUi([&] {
        if (facet::SelectableList("Fruit", &selection, kFruit, {.visibleRows = 5}))
            ++changes;
        session.Track("fruit");
    });
    session.Frame();
    const auto row = [&](int i) { return BoxRowCenter(session.ItemRect("fruit"), 5, i); };
    session.Click(row(0));
    CHECK(selection.Size == 1);
    CHECK(selection.Contains(0));
    // Shift+click: the range 0 to 4 without the disabled Cherry.
    session.KeyDown(ImGuiMod_Shift);
    session.Click(row(4));
    session.KeyUp(ImGuiMod_Shift);
    CHECK(selection.Size == 4);
    CHECK_FALSE(selection.Contains(2));
    // Ctrl+click toggles one row.
    session.KeyDown(ImGuiMod_Ctrl);
    session.Click(row(1));
    session.KeyUp(ImGuiMod_Ctrl);
    CHECK(selection.Size == 3);
    CHECK_FALSE(selection.Contains(1));
    // A plain click selects only that row.
    session.Click(row(3));
    CHECK(selection.Size == 1);
    CHECK(selection.Contains(3));
    CHECK(changes >= 4);
}

TEST_CASE("A selectable list extends with Shift and arrows, selects all with Ctrl+A and clears with Escape")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImGuiSelectionBasicStorage selection;
    session.SetUi([&] {
        facet::SelectableList("Fruit", &selection, kFruit, {.visibleRows = 5});
        session.Track("fruit");
    });
    session.Frame();
    session.Click(BoxRowCenter(session.ItemRect("fruit"), 5, 0));
    session.KeyPress(ImGuiKey_DownArrow | ImGuiMod_Shift);
    CHECK(selection.Size == 2);
    session.KeyPress(ImGuiKey_DownArrow | ImGuiMod_Shift);
    CHECK(selection.Size == 3);  // Cherry is skipped by the arrows and left out
    CHECK(selection.Contains(3));
    CHECK_FALSE(selection.Contains(2));
    session.KeyPress(ImGuiKey_A | ImGuiMod_Ctrl);
    CHECK(selection.Size == 4);
    session.KeyPress(ImGuiKey_Escape);
    CHECK(selection.Size == 0);
}

TEST_CASE("A selectable list reports the row activated by double click or Enter")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImGuiSelectionBasicStorage selection;
    int activated = -1;
    session.SetUi([&] {
        facet::SelectableList("Fruit", &selection, kFruit, {.visibleRows = 5});
        session.Track("fruit");
        if (facet::SelectableListActivatedRow() >= 0)
            activated = facet::SelectableListActivatedRow();
    });
    session.Frame();
    session.DoubleClick(BoxRowCenter(session.ItemRect("fruit"), 5, 1));
    CHECK(activated == 1);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(activated == 4);
    CHECK(facet::SelectableListActivatedRow() == -1);  // outside the frame of the call
}

TEST_CASE("A read-only selectable list or one without storage changes nothing")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImGuiSelectionBasicStorage selection;
    selection.SetItemSelected(1, true);
    bool changed = false;
    session.SetUi([&] {
        changed |= facet::SelectableList("Read only", &selection, kFruit, {.visibleRows = 5, .readOnly = true});
        session.Track("readonly");
        changed |= facet::SelectableList("No storage", nullptr, kFruit, {.visibleRows = 5});
        session.Track("none");
    });
    session.Frame();
    session.Click(BoxRowCenter(session.ItemRect("readonly"), 5, 3));
    session.KeyPress(ImGuiKey_A | ImGuiMod_Ctrl);
    session.Click(BoxRowCenter(session.ItemRect("none"), 5, 3));
    CHECK_FALSE(changed);
    CHECK(selection.Size == 1);
    CHECK(selection.Contains(1));
}

TEST_CASE("Tab and Shift+Tab enter and leave a selectable list without changing the selection")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImGuiSelectionBasicStorage selection;
    selection.SetItemSelected(3, true);
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        facet::SelectableList("Fruit", &selection, kFruit, {.visibleRows = 5});
        session.Track("fruit");
        ImGui::Button("after");
        session.Track("after");
    });
    session.Frame();
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    const ImGuiID row = ImGui::GetFocusID();
    CHECK(row != session.ItemId("before"));
    CHECK(row != session.ItemId("after"));
    CHECK(selection.Size == 1);
    CHECK(selection.Contains(3));
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("after"));
    CHECK(selection.Size == 1);
    session.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    CHECK(ImGui::GetFocusID() == row);
    CHECK(selection.Size == 1);
    session.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    CHECK(ImGui::GetFocusID() == session.ItemId("before"));
    CHECK(selection.Size == 1);
}

// ---- MultiDropdown ----------------------------------------------------------------------------

TEST_CASE("A multi dropdown toggles rows by click and keeps its list open")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 5> checked = {false, true, false, false, false};
    int writes = 0;
    PopupProbe popup;
    session.SetUi([&] {
        if (facet::MultiDropdown("Fruit", checked, kFruit))
            ++writes;
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("fruit"));
    REQUIRE(popup.open);
    session.Click(popup.Row(0));
    CHECK(checked[0]);
    CHECK(popup.open);
    session.Click(popup.Row(1));
    CHECK_FALSE(checked[1]);
    session.Click(popup.Row(2));  // disabled
    CHECK_FALSE(checked[2]);
    CHECK(writes == 2);
    CHECK(popup.open);
    session.Click(session.ItemCenter("fruit"));
    CHECK_FALSE(popup.open);
}

TEST_CASE("A multi dropdown opens and toggles with the keyboard; Tab and Escape close it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 5> checked = {};
    PopupProbe popup;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        facet::MultiDropdown("Fruit", checked, kFruit);
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Space);
    REQUIRE(popup.open);
    session.KeyPress(ImGuiKey_Space);
    CHECK(checked[0]);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(checked[1]);
    CHECK(popup.open);
    session.KeyPress(ImGuiKey_Tab);
    CHECK_FALSE(popup.open);
    CHECK(checked[0]);
    CHECK(checked[1]);
    CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));
    session.KeyPress(ImGuiKey_DownArrow);
    CHECK(popup.open);
    session.KeyPress(ImGuiKey_Escape);
    CHECK_FALSE(popup.open);
}

TEST_CASE("The select-all row of a multi dropdown checks or clears every enabled item")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 5> checked = {true, false, false, false, false};
    PopupProbe popup;
    session.SetUi([&] {
        facet::MultiDropdown("Fruit", checked, kFruit, {.selectAllRow = true});
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("fruit"));
    session.Click(popup.Row(0));  // Mixed: checks every enabled item
    CHECK(checked == std::array<bool, 5>{true, true, false, true, true});
    session.Seconds(0.5f);        // not a double click
    session.Click(popup.Row(0));  // On: clears them
    CHECK(checked == std::array<bool, 5>{false, false, false, false, false});
}

TEST_CASE("A multi dropdown never writes entries missing from its span, and a read-only one does not open")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 2> shortSpan = {};
    std::array<bool, 5> checked = {};
    PopupProbe popup;
    PopupProbe readOnly;
    session.SetUi([&] {
        facet::MultiDropdown("Short", shortSpan, kFruit, {.selectAllRow = true});
        session.Track("short");
        popup.Record("Short");
        facet::MultiDropdown("Read only", checked, kFruit, {.readOnly = true});
        session.Track("readonly");
        readOnly.Record("Read only");
    });
    session.Frame();
    session.Click(session.ItemCenter("short"));
    session.Click(popup.Row(0));
    CHECK(shortSpan == std::array<bool, 2>{true, true});
    session.Click(popup.Row(5));  // Elderberry: no entry to write
    CHECK(shortSpan == std::array<bool, 2>{true, true});
    session.KeyPress(ImGuiKey_Escape);
    session.Click(session.ItemCenter("readonly"));
    CHECK_FALSE(readOnly.open);
}

TEST_CASE("A searchable multi dropdown filters its rows and toggles the active one with Enter")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 5> checked = {};
    PopupProbe popup;
    session.SetUi([&] {
        facet::MultiDropdown("Fruit", checked, kFruit, {.searchable = true});
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("fruit"));
    session.Frames(2);
    session.Type("date");
    session.Frame();
    session.KeyPress(ImGuiKey_Enter);
    CHECK(checked[3]);
    CHECK(popup.open);
    session.KeyPress(ImGuiKey_Escape);
    CHECK_FALSE(popup.open);
}

// ---- BeginCombo, ComboItem, EndCombo --------------------------------------------------------------

namespace
{

// A combo over kFruit whose rows are ComboItems; returns the row chosen this frame or -1.
int FruitCombo(const char* label, int current, const facet::ComboOptions& options = {})
{
    int chosen = -1;
    if (facet::BeginCombo(label, kFruit[current].label, options))
    {
        for (int i = 0; i < static_cast<int>(std::size(kFruit)); ++i)
        {
            ImGui::PushID(i);
            ImGui::BeginDisabled(kFruit[i].disabled);
            if (facet::ComboItem(kFruit[i].label, i == current, {.detail = kFruit[i].detail}))
                chosen = i;
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        facet::EndCombo();
    }
    return chosen;
}

} // namespace

TEST_CASE("A combo opens on a click, its rows are chosen by click, and it closes")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int current = 0;
    PopupProbe popup;
    session.SetUi([&] {
        if (const int chosen = FruitCombo("Fruit", current); chosen >= 0)
            current = chosen;
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("fruit"));
    REQUIRE(popup.open);
    session.Click(popup.Row(3));
    CHECK(current == 3);
    CHECK_FALSE(popup.open);
    // A disabled row is shown but refused.
    session.Click(session.ItemCenter("fruit"));
    session.Click(popup.Row(2));
    CHECK(current == 3);
    CHECK(popup.open);
}

TEST_CASE("A combo list opened near the window edge at scale 0.75 keeps its rows where they are drawn")
{
    // A row click on a combo near the bottom of the window once chose nothing in a selftest at
    // this scale until the script scrolled the field away from the edge. The list there opens
    // above the field (eight rows do not fit below before it knows it has five) or right above the
    // edge: wherever it goes, its rows stay put from the first frame on and a click on one picks it.
    facet::SetUiScale(0.75f);
    struct ScaleGuard
    {
        ~ScaleGuard() { facet::SetUiScale(1.0f); }
    } scaleGuard;
    for (const float fromBottom : {150.0f, 40.0f, 4.0f})  // pixels from the field to the display bottom
    {
        CAPTURE(fromBottom);
        facet::test::Session session;
        REQUIRE(session.Ready());
        int current = 0;
        PopupProbe popup;
        session.SetUi([&] {
            const float height = facet::ControlHeight(facet::ControlSize::Regular);
            ImGui::SetCursorScreenPos(ImVec2(40.0f, ImGui::GetIO().DisplaySize.y - fromBottom - height));
            if (facet::BeginCombo("Fruit", kFruit[current].label))
            {
                for (int i = 0; i < static_cast<int>(std::size(kFruit)); ++i)
                {
                    ImGui::PushID(i);
                    ImGui::BeginDisabled(kFruit[i].disabled);
                    if (facet::ComboItem(kFruit[i].label, i == current))
                        current = i;
                    session.Track("row" + std::to_string(i));
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                facet::EndCombo();
            }
            session.Track("fruit");
            popup.Record("Fruit");
        });
        session.Frame();
        session.MouseMove(session.ItemCenter("fruit"));
        session.MouseDown();
        session.MouseUp();  // the list opens on this frame, hidden while Dear ImGui measures it
        // The first frame the list is drawn.
        const auto shown = [&] {
            char name[32];
            std::snprintf(name, sizeof(name), "##Popup_%08x", popup.level);  // Dear ImGui's popup window
            const ImGuiWindow* window = ImGui::FindWindowByName(name);
            return window != nullptr && window->Active && !window->Hidden;
        };
        for (int i = 0; i < 4 && !shown(); ++i)
            session.Frame();
        REQUIRE(popup.open);
        REQUIRE(shown());
        const ImRect first = session.ItemRect("row3");
        session.Frames(3);
        const ImRect settled = session.ItemRect("row3");
        CHECK(settled.Min.y == doctest::Approx(first.Min.y));
        CHECK(settled.Min.x == doctest::Approx(first.Min.x));
        // The row sits where the list geometry puts it, inside the list and the display.
        CHECK(settled.GetCenter().y == doctest::Approx(popup.Row(3).y).epsilon(0.001));
        CHECK(settled.Min.y >= popup.rect.Min.y);
        CHECK(settled.Max.y <= popup.rect.Max.y);
        CHECK(popup.rect.Max.y <= ImGui::GetIO().DisplaySize.y);
        session.Click(settled.GetCenter());
        CHECK(current == 3);
        CHECK_FALSE(popup.open);
    }
}

TEST_CASE("A combo opens with Enter on the selected row; the arrows and Enter choose, Escape closes")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int current = 3;
    PopupProbe popup;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        if (const int chosen = FruitCombo("Fruit", current); chosen >= 0)
            current = chosen;
        session.Track("fruit");
        popup.Record("Fruit");
    });
    session.Frame();
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Enter);
    REQUIRE(popup.open);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(current == 4);
    CHECK_FALSE(popup.open);
    CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));
    session.KeyPress(ImGuiKey_DownArrow);
    CHECK(popup.open);
    session.KeyPress(ImGuiKey_UpArrow);
    session.KeyPress(ImGuiKey_Escape);
    CHECK_FALSE(popup.open);
    CHECK(current == 4);
    CHECK(ImGui::GetFocusID() == session.ItemId("fruit"));
}

TEST_CASE("A combo list is at most maxVisibleRows rows tall and a read-only combo does not open")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    PopupProbe shortList;
    PopupProbe readOnly;
    session.SetUi([&] {
        FruitCombo("Small", 0, {.maxVisibleRows = 2});
        session.Track("small");
        shortList.Record("Small");
        FruitCombo("Read only", 0, {.readOnly = true});
        session.Track("readonly");
        readOnly.Record("Read only");
    });
    session.Frame();
    session.Click(session.ItemCenter("small"));
    session.Frames(2);
    REQUIRE(shortList.open);
    const float rows = fi::ListRowHeight(facet::ControlSize::Regular);
    CHECK(shortList.rect.GetHeight() < rows * 3.0f);
    CHECK(shortList.rect.GetHeight() >= rows * 2.0f);
    session.KeyPress(ImGuiKey_Escape);
    session.Click(session.ItemCenter("readonly"));
    CHECK_FALSE(readOnly.open);
}

TEST_CASE("A combo item outside a combo is reported and returns false")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool result = true;
    int reported = 0;
    session.SetUi([&] {
        const int before = facet::internal::UsageErrorCount();
        result = facet::ComboItem("Stray", true);
        reported = facet::internal::UsageErrorCount() - before;
    });
    session.Frame();
    CHECK_FALSE(result);
    CHECK(reported == 1);
}

namespace
{

// Whether `text` contains `part`, ignoring ASCII case; an empty part is in every text.
bool ContainsText(const char* text, const char* part)
{
    return part[0] == '\0' || ImStristr(text, nullptr, part, nullptr) != nullptr;
}

// A combo over kAccounts with a group header before each group. The rows kept are those whose
// label or detail contains the filter text (ComboFilterText, "" unless searchable). Tracks
// "account<i>" per row and records the filter text. Returns the item chosen, -1 for none.
struct AccountCombo
{
    int current = 0;
    std::string filter;
    bool outsideEmpty = false;  // ComboFilterText outside the combo was ""

    void Ui(facet::test::Session& session, const char* label, const facet::ComboOptions& options)
    {
        if (facet::BeginCombo(label, current >= 0 ? kAccounts[current].label : nullptr, options))
        {
            filter = facet::ComboFilterText();
            const char* group = nullptr;
            for (int i = 0; i < static_cast<int>(std::size(kAccounts)); ++i)
            {
                const facet::ChoiceItem& item = kAccounts[i];
                if (!ContainsText(item.label, filter.c_str()) && !ContainsText(item.detail, filter.c_str()))
                    continue;
                if (group == nullptr || std::strcmp(group, item.group) != 0)
                {
                    group = item.group;
                    facet::ComboGroupHeader(group);
                }
                ImGui::PushID(i);
                if (facet::ComboItem(item.label, i == current, {.detail = item.detail}))
                    current = i;
                session.Track("account" + std::to_string(i));
                ImGui::PopID();
            }
            facet::EndCombo();
        }
        outsideEmpty = std::strcmp(facet::ComboFilterText(), "") == 0;
    }
};

} // namespace

TEST_CASE("Combo group headers take a row of the list height, cannot be chosen, and the arrows skip them")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    AccountCombo combo;
    PopupProbe popup;
    session.SetUi([&] {
        combo.Ui(session, "Account", {});
        session.Track("account");
        popup.Record("Account");
    });
    session.Frame();
    session.Click(session.ItemCenter("account"));
    session.Frames(2);
    REQUIRE(popup.open);
    CHECK(combo.filter.empty());
    // Six rows (two headers, four accounts) at most popupRows tall.
    const float row = fi::ListRowHeight(facet::ControlSize::Regular);
    CHECK(popup.rect.GetHeight() >= row * 6.0f);
    CHECK(popup.rect.GetHeight() < row * 7.0f);
    CHECK(session.ItemRect("account0").GetCenter().y == doctest::Approx(popup.Row(1).y));
    CHECK(session.ItemRect("account2").GetCenter().y == doctest::Approx(popup.Row(4).y));
    // A click on a header chooses nothing and keeps the list open.
    session.Click(popup.Row(3));
    CHECK(popup.open);
    CHECK(combo.current == 0);
    // The keys: the list opened on Account 1; Down to Kestrel, Down past the header to Account 3.
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(combo.current == 2);
    CHECK_FALSE(popup.open);
}

TEST_CASE("A searchable combo filters with the field above its rows; the arrows move the active row and Enter chooses")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    AccountCombo combo;
    PopupProbe popup;
    session.SetUi([&] {
        combo.Ui(session, "Account", {.searchable = true});
        session.Track("account");
        popup.Record("Account");
    });
    session.Frame();
    session.Click(session.ItemCenter("account"));
    session.Frames(2);
    REQUIRE(popup.open);
    // The field has the keyboard: typing filters. "z" keeps Kestrel, Account 3 and Account 4 by their
    // logins; the active row is the first of them.
    session.Type("z");
    session.Frame();
    CHECK(combo.filter == "z");
    CHECK(session.ItemRect("account0").GetWidth() == 0.0f);
    session.KeyPress(ImGuiKey_DownArrow);  // past the header of Team South
    session.KeyPress(ImGuiKey_Enter);
    CHECK(combo.current == 2);
    CHECK_FALSE(popup.open);
    CHECK(ImGui::GetFocusID() == session.ItemId("account"));

    // It opens again with an empty filter on the selected row; Up passes the header, Tab chooses.
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(2);
    REQUIRE(popup.open);
    CHECK(combo.filter.empty());
    session.KeyPress(ImGuiKey_UpArrow);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(combo.current == 1);
    CHECK_FALSE(popup.open);

    // A text without matches shows no row: Enter chooses nothing, Escape closes.
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(2);
    session.Type("q");
    session.Frame();
    session.KeyPress(ImGuiKey_Enter);
    CHECK(popup.open);
    CHECK(combo.current == 1);
    session.KeyPress(ImGuiKey_Escape);
    CHECK_FALSE(popup.open);
    CHECK(combo.current == 1);
    CHECK(ImGui::GetFocusID() == session.ItemId("account"));

    // The pointer moving over a row makes it the active row; a click chooses it.
    session.Click(session.ItemCenter("account"));
    session.Frames(2);
    session.MouseMove(session.ItemCenter("account3"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK(combo.current == 3);
    CHECK(combo.outsideEmpty);
}

TEST_CASE("A searchable combo keeps its height while filtering, and its field does not scroll with the rows")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    AccountCombo combo;
    PopupProbe popup;
    session.SetUi([&] {
        combo.Ui(session, "Account", {.maxVisibleRows = 3, .searchable = true});
        session.Track("account");
        popup.Record("Account");
    });
    session.Frame();
    session.Click(session.ItemCenter("account"));
    session.Frames(2);
    REQUIRE(popup.open);
    const ImRect opened = popup.rect;
    // The field takes a control height above the first row.
    const float row = fi::ListRowHeight(facet::ControlSize::Regular);
    CHECK(session.ItemRect("account0").Min.y - opened.Min.y >= facet::ControlHeight(facet::ControlSize::Regular));
    CHECK(opened.GetHeight() < facet::ControlHeight(facet::ControlSize::Regular) + row * 4.0f + 1.0f);
    for (const char* typed : {"z", "4"})
    {
        session.Type(typed);
        session.Frame();
        CHECK(popup.rect.Min.y == doctest::Approx(opened.Min.y));
        CHECK(popup.rect.GetHeight() == doctest::Approx(opened.GetHeight()));
    }
    session.KeyPress(ImGuiKey_Backspace);
    session.KeyPress(ImGuiKey_Backspace);
    CHECK(combo.filter.empty());

    // The wheel scrolls the rows under the field; the list and the field stay, and typing goes on.
    const float before = session.ItemRect("account1").Min.y;
    session.Wheel(session.ItemCenter("account1"), -2.0f);
    session.Frames(30);
    CHECK(session.ItemRect("account1").Min.y < before);
    CHECK(popup.rect.Min.y == doctest::Approx(opened.Min.y));
    CHECK(popup.rect.GetHeight() == doctest::Approx(opened.GetHeight()));
    session.Type("k");
    session.Frame();
    CHECK(combo.filter == "k");
}

TEST_CASE("A combo with headers or a filter draws its settled picture from the frame it opens and each change")
{
    ListsMotionOff motion;
    for (const bool searchable : {false, true})
    {
        CAPTURE(searchable);
        facet::test::Session session;
        REQUIRE(session.Ready());
        AccountCombo combo;
        PopupProbe popup;
        session.SetUi([&] {
            combo.Ui(session, "Account", {.searchable = searchable});
            session.Track("account");
            popup.Record("Account");
        });
        session.Frame();
        // Open once by click so the list has been measured, close it with Escape (the focus stays on
        // the field), and move the pointer away.
        session.Click(session.ItemCenter("account"));
        session.Frames(2);
        session.KeyPress(ImGuiKey_Escape);
        session.MouseMove(kPointerAway);
        session.Frames(2);
        REQUIRE_FALSE(popup.open);

        // Down opens the list. Its frame draws no list yet (see LevelDrawn); from the next frame on
        // every frame draws the settled picture. (Enter would open it too, but Dear ImGui then shows the
        // field hovered for NAV_ACTIVATE_HIGHLIGHT_TIMER, 0.1 seconds, as after any key activation.)
        session.KeyDown(ImGuiKey_DownArrow);
        CHECK_FALSE(LevelDrawn(popup.level));
        session.KeyUp(ImGuiKey_DownArrow);
        CHECK(LevelDrawn(popup.level));
        CHECK(FirstUnsettledFrame(session) == -1);
        REQUIRE(popup.open);
        session.Frames(2);
        if (!searchable)
            continue;
        // Rows and headers go and come back: "z" drops Account 1, "z4" also the Team North header,
        // "q" every row (the empty state), then back to "z".
        for (const char* typed : {"z", "4", "q"})
        {
            CAPTURE(std::string(typed));
            session.Type(typed);
            CHECK(FirstUnsettledFrame(session) == -1);
        }
        for (int i = 0; i < 2; ++i)
        {
            CAPTURE(i);
            session.KeyDown(ImGuiKey_Backspace);
            const std::uint64_t erased = session.FrameHash();
            session.KeyUp(ImGuiKey_Backspace);
            CHECK(FirstUnsettledFrame(session, 12, {erased}) == -1);
        }
    }
}

TEST_CASE("A scrolled searchable combo shows the new rows from the top on the frame its filter changes")
{
    ListsMotionOff motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    AccountCombo combo;
    PopupProbe popup;
    session.SetUi([&] {
        combo.Ui(session, "Account", {.maxVisibleRows = 3, .searchable = true});
        session.Track("account");
        popup.Record("Account");
    });
    session.Frame();
    session.Click(session.ItemCenter("account"));
    session.Frames(2);
    REQUIRE(popup.open);
    // The first row under the first header, before any scrolling.
    const float top = session.ItemRect("account0").Min.y;
    session.Wheel(session.ItemCenter("account1"), -3.0f);
    session.MouseMove(kPointerAway);
    session.Frames(10);
    REQUIRE(session.ItemRect("account0").Min.y < top);
    // With "z", Kestrel is the first row under the first header, at the top from the frame of the key.
    session.Type("z");
    CHECK(session.ItemRect("account1").Min.y == doctest::Approx(top));
    // The scrollbar follows the rows in that frame, and the frame the area lays out at its full
    // width on trial is not shown: every frame from the key on draws the settled picture.
    CHECK(FirstUnsettledFrame(session) == -1);
    CHECK(session.ItemRect("account1").Min.y == doctest::Approx(top));
}

TEST_CASE("A combo's own content stands above the rows and does not scroll with them")
{
    ListsMotionOff motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    struct Top
    {
        facet::test::Session* session = nullptr;
        int presses = 0;
        float available = 0.0f;
        int calls = 0;
    };
    Top top;
    top.session = &session;
    AccountCombo combo;
    PopupProbe popup;
    session.SetUi([&] {
        facet::ComboOptions options;
        options.maxVisibleRows = 3;
        options.top = [](void* user) {
            Top& state = *static_cast<Top*>(user);
            ++state.calls;
            state.available = ImGui::GetContentRegionAvail().x;
            if (facet::Button("Add an account", {.width = facet::kFill}))
                ++state.presses;
            state.session->Track("top");
        };
        options.topUser = &top;
        combo.Ui(session, "Account", options);
        session.Track("account");
        popup.Record("Account");
    });
    session.Frame();
    // The content is drawn only while the list is open.
    CHECK(top.calls == 0);
    session.Click(session.ItemCenter("account"));
    session.Frames(3);
    REQUIRE(popup.open);
    const ImRect button = session.ItemRect("top");
    const ImRect first = session.ItemRect("account0");
    // In the list, above the first row, as wide as the rows.
    CHECK(button.Min.y >= popup.rect.Min.y);
    CHECK(button.Max.y <= first.Min.y);
    CHECK(button.GetWidth() == doctest::Approx(top.available));
    // As wide as the list: the rows lie inside it, between the area's padding and its gutter.
    CHECK(button.Min.x <= first.Min.x);
    CHECK(button.Max.x >= first.Max.x);
    CHECK(button.Max.x <= popup.rect.Max.x);
    CHECK(popup.rect.Max.y >= first.Max.y);

    // The wheel scrolls the rows under it; the content stays.
    session.Wheel(session.ItemCenter("account1"), -2.0f);
    session.MouseMove(kPointerAway);
    session.Frames(30);
    CHECK(session.ItemRect("account1").Min.y < first.Max.y);
    CHECK(session.ItemRect("top").Min.y == doctest::Approx(button.Min.y));
    CHECK(FirstUnsettledFrame(session, 6) == -1);

    // Its items work like any other, and the list stays open.
    session.Click(session.ItemCenter("top"));
    session.Frames(2);
    CHECK(top.presses == 1);
    CHECK(popup.open);
}

TEST_CASE("A combo group header outside a combo is reported, and the filter text there is empty")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int reported = 0;
    std::string text = "unset";
    session.SetUi([&] {
        const int before = facet::internal::UsageErrorCount();
        facet::ComboGroupHeader("Stray");
        reported = facet::internal::UsageErrorCount() - before;
        text = facet::ComboFilterText();
    });
    session.Frame();
    CHECK(reported == 1);
    CHECK(text.empty());
}

// ---- TreeView -------------------------------------------------------------------------------------

namespace
{

// A tree of two groups: Group 1 (Item 1, Item 2), Group 2 (Item 3), and a top-level Item 4.
struct TreeUi
{
    ImGuiSelectionBasicStorage selection;
    facet::TreeViewOptions options;
    bool group2Loading = false;
    bool group2Toggled = false;
    int activated = 0;
    bool open = false;
    bool selectionChanged = false;

    void Ui(facet::test::Session& session)
    {
        open = facet::BeginTreeView("tree", &selection, options);
        session.Track("tree");
        if (!open)
            return;
        if (facet::BeginTreeNode("Group 1", {.icon = facet::Icon("folder"), .defaultOpen = true, .id = 1}))
        {
            session.Track("group1");
            if (facet::TreeLeaf("Item 1", {.id = 11}))
                activated = 11;
            session.Track("item1");
            if (facet::TreeLeaf("Item 2", {.id = 12}))
                activated = 12;
            session.Track("item2");
            facet::EndTreeNode();
        }
        else
        {
            session.Track("group1");
        }
        const bool group2 = facet::BeginTreeNode("Group 2", {.id = 2, .loading = group2Loading});
        session.Track("group2");
        if (ImGui::IsItemToggledOpen())
            group2Toggled = true;
        if (group2)
        {
            if (!group2Loading && facet::TreeLeaf("Item 3", {.id = 21}))
                activated = 21;
            session.Track("item3");
            facet::EndTreeNode();
        }
        if (facet::TreeLeaf("Item 4", {.id = 4}))
            activated = 4;
        session.Track("item4");
        facet::EndTreeView();
        selectionChanged = selectionChanged || facet::TreeViewSelectionChanged();
    }
};

} // namespace

TEST_CASE("A tree view selects nodes by click, Ctrl and Shift click, and keeps them when a parent closes")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TreeUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("item1"));
    CHECK(ui.selection.Contains(11));
    CHECK(ui.selectionChanged);
    session.KeyDown(ImGuiMod_Ctrl);
    session.Click(session.ItemCenter("item4"));
    session.KeyUp(ImGuiMod_Ctrl);
    CHECK(ui.selection.Size == 2);
    // Closing Group 1 with its expander keeps Item 1 selected.
    const ImRect group = session.ItemRect("group1");
    const float indent = facet::Px(facet::T().list.indent);
    session.Click(ImVec2(group.Min.x + facet::Px(facet::T().spacing.xs) + indent * 0.5f, group.GetCenter().y));
    CHECK(ui.selection.Contains(11));
    CHECK(ui.selection.Size == 2);
    // Shift+click from Item 4 up to Group 1 selects the visible nodes between.
    session.KeyDown(ImGuiMod_Shift);
    session.Click(session.ItemCenter("group1"));
    session.KeyUp(ImGuiMod_Shift);
    CHECK(ui.selection.Contains(1));
    CHECK(ui.selection.Contains(2));
    CHECK(ui.selection.Contains(4));
}

TEST_CASE("Left and Right close, open and move between parent and child in a tree view")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TreeUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("item2"));
    session.KeyPress(ImGuiKey_LeftArrow);  // a leaf: to its parent
    CHECK(ImGui::GetFocusID() == session.ItemId("group1"));
    session.KeyPress(ImGuiKey_LeftArrow);  // an open node: closes
    session.Frame();
    CHECK(session.ItemRect("item1").GetHeight() == 0.0f);
    session.KeyPress(ImGuiKey_RightArrow);  // a closed node: opens
    session.Frame();
    CHECK(session.ItemRect("item1").GetHeight() > 0.0f);
    session.KeyPress(ImGuiKey_RightArrow);  // an open node: to its first child
    CHECK(ImGui::GetFocusID() == session.ItemId("item1"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.activated == 11);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_DownArrow);
    CHECK(ImGui::GetFocusID() == session.ItemId("group2"));
}

TEST_CASE("A tree view reports a toggle for lazy children and shows a loading row under an open node")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TreeUi ui;
    ui.group2Loading = true;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    const float before = session.ItemRect("item4").Min.y;
    session.Click(session.ItemCenter("group2"));
    session.KeyPress(ImGuiKey_RightArrow);
    session.Frame();
    CHECK(ui.group2Toggled);
    // The loading row takes one row between Group 2 and Item 4.
    CHECK(session.ItemRect("item4").Min.y == doctest::Approx(before + fi::ListRowHeight(facet::ControlSize::Regular)));
}

TEST_CASE("Tree rows of every level span the width of the view at the list row height")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TreeUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    // The indent (list.indent per level) moves the row content, not the row: the selection and hover
    // fills of a child reach as far left as its parent's.
    CHECK(session.ItemRect("item1").Min.x == doctest::Approx(session.ItemRect("group1").Min.x));
    CHECK(session.ItemRect("item1").GetHeight() == doctest::Approx(fi::ListRowHeight(facet::ControlSize::Regular)));
}

TEST_CASE("A tree view in the loading or error state draws the state and returns false")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TreeUi ui;
    ui.options.state = facet::DataState::Loading;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    CHECK_FALSE(ui.open);
    CHECK(session.ItemRect("tree").GetHeight() >= fi::ListRowHeight(facet::ControlSize::Regular));
    ui.options.state = facet::DataState::Error;
    session.Frame();
    CHECK_FALSE(ui.open);
    CHECK(facet::internal::OpenScopeCount() == 0);
}

TEST_CASE("Tab enters a tree view with a selection at its first node and leaves it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TreeUi ui;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        ui.Ui(session);
        ImGui::Button("after");
        session.Track("after");
    });
    session.Frames(2);
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("group1"));
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("after"));
    CHECK(ui.selection.Size == 0);
}

// ---- ReorderableList ------------------------------------------------------------------------------

namespace
{

// A reorderable list over five items with stable ids that applies every move it reports.
struct ReorderUi
{
    std::array<facet::ChoiceItem, 5> items = {{{.label = "Item 1", .id = 1},
                                               {.label = "Item 2", .id = 2},
                                               {.label = "Item 3", .id = 3},
                                               {.label = "Item 4", .id = 4},
                                               {.label = "Item 5", .id = 5}}};
    facet::ReorderableListOptions options;
    facet::ReorderMove last;
    int moves = 0;

    void Ui(facet::test::Session& session)
    {
        facet::ReorderMove move;
        if (facet::ReorderableList("reorder", &move, items, options))
        {
            last = move;
            ++moves;
            facet::ApplyReorderMove(items, move);
        }
        session.Track("reorder");
    }

    // The ids in their current order.
    std::array<ImGuiID, 5> Order() const
    {
        std::array<ImGuiID, 5> order{};
        for (std::size_t i = 0; i < items.size(); ++i)
            order[i] = items[i].id;
        return order;
    }

    static ImVec2 Row(const facet::test::Session& session, int index, float fraction = 0.5f)
    {
        const ImRect rect = session.ItemRect("reorder");
        const float height = fi::ListRowHeight(facet::ControlSize::Regular);
        return ImVec2(rect.GetCenter().x, rect.Min.y + height * (static_cast<float>(index) + fraction));
    }
};

} // namespace

TEST_CASE("Dragging a row reports the move in both directions")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ReorderUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    // Item 1 dropped in the lower half of row 2 lands after Item 3: from 0 to 2.
    session.Drag({ReorderUi::Row(session, 0), ReorderUi::Row(session, 1), ReorderUi::Row(session, 2, 0.8f)}, 6);
    session.Frames(2);
    CHECK(ui.moves == 1);
    CHECK(ui.last.from == 0);
    CHECK(ui.last.to == 2);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{2, 3, 1, 4, 5});
    // Item 5 dropped on the upper half of row 0 lands first: from 4 to 0.
    session.Drag({ReorderUi::Row(session, 4), ReorderUi::Row(session, 2), ReorderUi::Row(session, 0, 0.2f)}, 6);
    session.Frames(2);
    CHECK(ui.moves == 2);
    CHECK(ui.last.from == 4);
    CHECK(ui.last.to == 0);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{5, 2, 3, 1, 4});
}

TEST_CASE("A drag canceled with Escape or dropped on its own place moves nothing")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ReorderUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.MouseMove(ReorderUi::Row(session, 1));
    session.MouseDown();
    session.MouseMove(ReorderUi::Row(session, 2));
    session.MouseMove(ReorderUi::Row(session, 3, 0.8f));
    session.Frames(2);
    session.KeyPress(ImGuiKey_Escape);
    session.MouseUp();
    session.Frames(2);
    CHECK(ui.moves == 0);
    session.Drag({ReorderUi::Row(session, 2), ReorderUi::Row(session, 2, 0.9f), ReorderUi::Row(session, 2, 0.6f)}, 6);
    session.Frames(2);
    CHECK(ui.moves == 0);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{1, 2, 3, 4, 5});
}

TEST_CASE("Alt+Up and Alt+Down move the focused row and the focus stays on it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ReorderUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(ReorderUi::Row(session, 1));
    session.KeyPress(ImGuiKey_DownArrow | ImGuiMod_Alt);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{1, 3, 2, 4, 5});
    CHECK(ui.last.from == 1);
    CHECK(ui.last.to == 2);
    session.KeyPress(ImGuiKey_DownArrow | ImGuiMod_Alt);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{1, 3, 4, 2, 5});
    session.KeyPress(ImGuiKey_UpArrow | ImGuiMod_Alt);
    session.KeyPress(ImGuiKey_UpArrow | ImGuiMod_Alt);
    session.KeyPress(ImGuiKey_UpArrow | ImGuiMod_Alt);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{2, 1, 3, 4, 5});
    // At the top Alt+Up does nothing.
    session.KeyPress(ImGuiKey_UpArrow | ImGuiMod_Alt);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{2, 1, 3, 4, 5});
    CHECK(ui.moves == 5);
}

TEST_CASE("Space picks a row up, the arrows move it, Space drops it and Escape puts it back")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ReorderUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(ReorderUi::Row(session, 0));
    session.KeyPress(ImGuiKey_Space);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Escape);
    session.Frames(2);
    CHECK(ui.moves == 0);
    session.KeyPress(ImGuiKey_Space);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Space);
    session.Frames(2);
    CHECK(ui.moves == 1);
    CHECK(ui.last.from == 0);
    CHECK(ui.last.to == 2);
    CHECK(ui.Order() == std::array<ImGuiID, 5>{2, 3, 1, 4, 5});
}

TEST_CASE("A read-only reorderable list moves nothing")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ReorderUi ui;
    ui.options.readOnly = true;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Drag({ReorderUi::Row(session, 0), ReorderUi::Row(session, 3, 0.8f)}, 6);
    session.Click(ReorderUi::Row(session, 1));
    session.KeyPress(ImGuiKey_DownArrow | ImGuiMod_Alt);
    session.Frames(2);
    CHECK(ui.moves == 0);
}

TEST_CASE("A drag resting at the edge of a scroll area around a reorderable list scrolls it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ReorderUi ui;
    float scroll = 0.0f;
    session.SetUi([&] {
        if (fi::BeginScrollAreaCore("area", {.size = ImVec2(300.0f, 90.0f)}))
        {
            ui.Ui(session);
            scroll = ImGui::GetScrollY();
            fi::EndScrollAreaCore();
        }
        session.Track("area");
    });
    session.Frames(2);
    const ImRect area = session.ItemRect("area");
    const ImVec2 edge(area.GetCenter().x, area.Max.y - 4.0f);
    session.DragAndHold({ReorderUi::Row(session, 0), edge}, 6, 30);
    session.Frames(2);
    CHECK(scroll > 0.0f);
}

// ---- CheckboxTree ---------------------------------------------------------------------------------

namespace
{

// Group 1 (Item 1, Item 2), Group 2 (Item 3 (Item 4)).
const facet::CheckTreeItem kCheckItems[] = {
    {.label = "Group 1"},
    {.label = "Item 1", .depth = 1},
    {.label = "Item 2", .depth = 1},
    {.label = "Group 2"},
    {.label = "Item 3", .depth = 1},
    {.label = "Item 4", .depth = 2},
};

// The center of visible row `row` of a tree that fits its rows (the area padding, then the rows).
ImVec2 TreeRowCenter(const ImRect& rect, int row)
{
    const float height = fi::ListRowHeight(facet::ControlSize::Regular);
    return ImVec2(rect.GetCenter().x, rect.Min.y + fi::FocusRingOutset() + height * (static_cast<float>(row) + 0.5f));
}

using States = std::array<facet::CheckState, 6>;
constexpr facet::CheckState kOff = facet::CheckState::Off;
constexpr facet::CheckState kOn = facet::CheckState::On;
constexpr facet::CheckState kMixed = facet::CheckState::Mixed;

} // namespace

TEST_CASE("A checkbox tree cascades a toggle to the children and up to the parents")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    States states = {kOff, kOff, kOff, kOff, kOff, kOff};
    int writes = 0;
    session.SetUi([&] {
        if (facet::CheckboxTree("checks", states, kCheckItems))
            ++writes;
        session.Track("checks");
    });
    session.Frames(2);
    const ImRect rect = session.ItemRect("checks");
    session.Click(TreeRowCenter(rect, 1));  // Item 1
    CHECK(states == States{kMixed, kOn, kOff, kOff, kOff, kOff});
    session.Click(TreeRowCenter(rect, 2));  // Item 2
    CHECK(states == States{kOn, kOn, kOn, kOff, kOff, kOff});
    session.Click(TreeRowCenter(rect, 0));  // Group 1: On becomes Off for the whole group
    CHECK(states == States{kOff, kOff, kOff, kOff, kOff, kOff});
    session.Click(TreeRowCenter(rect, 5));  // Item 4: Item 3 and Group 2 follow
    CHECK(states == States{kOff, kOff, kOff, kOn, kOn, kOn});
    CHECK(writes == 4);
}

TEST_CASE("Space toggles a checkbox tree node, Enter and the arrows open and close it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    States states = {kOff, kOff, kOff, kOff, kOff, kOff};
    session.SetUi([&] {
        facet::CheckboxTree("checks", states, kCheckItems);
        session.Track("checks");
    });
    session.Frames(2);
    const float before = session.ItemRect("checks").GetHeight();
    session.Click(TreeRowCenter(session.ItemRect("checks"), 1));
    CHECK(states == States{kMixed, kOn, kOff, kOff, kOff, kOff});
    // After a click the first navigation key shows the focus (Dear ImGui's rule); Up moves to Group 1.
    session.KeyPress(ImGuiKey_UpArrow);
    session.KeyPress(ImGuiKey_Space);
    CHECK(states == States{kOn, kOn, kOn, kOff, kOff, kOff});
    session.KeyPress(ImGuiKey_Space);
    CHECK(states == States{kOff, kOff, kOff, kOff, kOff, kOff});
    session.KeyPress(ImGuiKey_Space);
    CHECK(states == States{kOn, kOn, kOn, kOff, kOff, kOff});
    session.KeyPress(ImGuiKey_Enter);  // closes Group 1 without a toggle
    session.Frames(2);
    CHECK(states == States{kOn, kOn, kOn, kOff, kOff, kOff});
    CHECK(session.ItemRect("checks").GetHeight() < before);
    session.KeyPress(ImGuiKey_RightArrow);
    session.Frames(2);
    CHECK(session.ItemRect("checks").GetHeight() == doctest::Approx(before));
}

TEST_CASE("Without cascade a checkbox tree toggles one node, and missing entries are never written")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    States states = {kOff, kOff, kOff, kOff, kOff, kOff};
    std::array<facet::CheckState, 2> shortStates = {kOff, kOff};
    session.SetUi([&] {
        facet::CheckboxTree("plain", states, kCheckItems, {.cascade = false});
        session.Track("plain");
        facet::CheckboxTree("short", shortStates, kCheckItems);
        session.Track("short");
    });
    session.Frames(2);
    session.Click(TreeRowCenter(session.ItemRect("plain"), 0));
    CHECK(states == States{kOn, kOff, kOff, kOff, kOff, kOff});
    // Item 1 is the last entry of the short span; the group's other child counts as Off.
    session.Click(TreeRowCenter(session.ItemRect("short"), 1));
    CHECK(shortStates == std::array<facet::CheckState, 2>{kMixed, kOn});
    session.Click(TreeRowCenter(session.ItemRect("short"), 2));  // Item 2: no entry
    CHECK(shortStates == std::array<facet::CheckState, 2>{kMixed, kOn});
}

TEST_CASE("A checkbox tree in a data state or read-only writes nothing")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    States states = {kOff, kOff, kOff, kOff, kOff, kOff};
    facet::DataState state = facet::DataState::Loading;
    bool readOnly = false;
    bool changed = false;
    session.SetUi([&] {
        changed |= facet::CheckboxTree("checks", states, kCheckItems, {.state = state, .readOnly = readOnly});
        session.Track("checks");
    });
    session.Frames(2);
    CHECK(session.ItemRect("checks").GetHeight() >= fi::ListRowHeight(facet::ControlSize::Regular));
    session.Click(TreeRowCenter(session.ItemRect("checks"), 0));
    state = facet::DataState::Ready;
    readOnly = true;
    session.Frames(2);
    session.Click(TreeRowCenter(session.ItemRect("checks"), 1));
    session.KeyPress(ImGuiKey_Space);
    CHECK_FALSE(changed);
    CHECK(states == States{kOff, kOff, kOff, kOff, kOff, kOff});
}

// ---- SearchableChecklist --------------------------------------------------------------------------

TEST_CASE("A searchable checklist toggles rows, filters them and selects all shown rows")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 5> checked = {};
    int writes = 0;
    session.SetUi([&] {
        if (facet::SearchableChecklist("Fruit", checked, kFruit, {.visibleRows = 6}))
            ++writes;
        session.Track("fruit");
    });
    session.Frames(2);
    const auto row = [&](int i) { return BoxRowCenter(session.ItemRect("fruit"), 6, i); };
    // Rows: Select all, Apple, Banana, Cherry (disabled), Date, Elderberry.
    session.Click(row(2));
    CHECK(checked == std::array<bool, 5>{false, true, false, false, false});
    session.Click(row(3));  // disabled
    CHECK(checked == std::array<bool, 5>{false, true, false, false, false});
    session.Click(row(0));  // Mixed: checks every enabled item
    CHECK(checked == std::array<bool, 5>{true, true, false, true, true});
    session.Click(row(0));  // On: clears them
    CHECK(checked == std::array<bool, 5>{false, false, false, false, false});
    CHECK(writes == 3);
}

TEST_CASE("Typing in the filter of a checklist narrows the rows; Tab and Space toggle from the keyboard")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 5> checked = {};
    session.SetUi([&] {
        facet::SearchableChecklist("Fruit", checked, kFruit, {.visibleRows = 6});
        session.Track("fruit");
    });
    session.Frames(2);
    const ImRect rect = session.ItemRect("fruit");
    // The filter field sits between the label line and the frame.
    const ImVec2 filter(rect.GetCenter().x, BoxRowCenter(rect, 6, 0).y - fi::ListRowHeight(facet::ControlSize::Regular));
    session.Click(filter);
    session.Type("date");
    session.Frame();
    session.Click(BoxRowCenter(rect, 6, 1));  // Select all, Date
    CHECK(checked == std::array<bool, 5>{false, false, false, true, false});
    session.Click(BoxRowCenter(rect, 6, 0));  // select all of the one match clears it
    CHECK(checked == std::array<bool, 5>{false, false, false, false, false});
    // Keyboard: Down moves to Date, Space toggles it.
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Space);
    CHECK(checked == std::array<bool, 5>{false, false, false, true, false});
}

TEST_CASE("A checklist with checkedFirst lists the checked items first and never writes missing entries")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::array<bool, 3> checked = {false, false, true};  // Cherry checked; Date and Elderberry have no entry
    session.SetUi([&] {
        facet::SearchableChecklist("Fruit", checked, kFruit, {.selectAllRow = false, .checkedFirst = true, .visibleRows = 5});
        session.Track("fruit");
    });
    session.Frames(2);
    const auto row = [&](int i) { return BoxRowCenter(session.ItemRect("fruit"), 5, i); };
    // Rows: Cherry (checked, disabled), Apple, Banana, Date, Elderberry.
    session.Click(row(1));
    CHECK(checked == std::array<bool, 3>{true, false, true});
    session.Click(row(3));  // Date: no entry
    CHECK(checked == std::array<bool, 3>{true, false, true});
}

// ---- TransferList ---------------------------------------------------------------------------------

namespace
{

// A transfer list over kFruit, four rows a side, without filter fields; rows of each side counted
// from the bottom of its frame (the widget has no message line).
struct TransferUi
{
    std::array<bool, 5> inTarget = {};
    facet::TransferListOptions options = {.searchable = false, .visibleRows = 4};
    int writes = 0;

    void Ui(facet::test::Session& session)
    {
        if (facet::TransferList("transfer", inTarget, kFruit, options))
            ++writes;
        session.Track("transfer");
    }

    static ImVec2 Row(const facet::test::Session& session, int side, int row)
    {
        const ImRect rect = session.ItemRect("transfer");
        const ImVec2 at = BoxRowCenter(rect, 4, row);
        return ImVec2(rect.Min.x + rect.GetWidth() * (side == 0 ? 0.2f : 0.8f), at.y);
    }

    // The Add (0) and Remove (1) buttons, stacked in the middle of the widget.
    static ImVec2 Button(const facet::test::Session& session, int which)
    {
        const ImRect rect = session.ItemRect("transfer");
        const float frameTop = BoxRowCenter(rect, 4, 0).y - fi::ListRowHeight(facet::ControlSize::Regular) * 0.5f -
                               fi::FocusRingOutset();
        const float middle = (frameTop + rect.Max.y) * 0.5f;
        const float height = facet::ControlHeight(facet::ControlSize::Regular);
        return ImVec2(rect.GetCenter().x, which == 0 ? middle - height * 0.5f - facet::Px(6.0f) : middle + height * 0.5f);
    }
};

} // namespace

TEST_CASE("A transfer list moves the selected rows with Add and Remove")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TransferUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    // Source rows: Apple, Banana, Cherry (disabled), Date.
    session.Click(TransferUi::Row(session, 0, 0));
    session.KeyDown(ImGuiMod_Ctrl);
    session.Click(TransferUi::Row(session, 0, 3));
    session.KeyUp(ImGuiMod_Ctrl);
    session.Click(TransferUi::Button(session, 0));
    CHECK(ui.inTarget == std::array<bool, 5>{true, false, false, true, false});
    CHECK(ui.writes == 1);
    // Target rows: Apple, Date. Remove takes Date back.
    session.Click(TransferUi::Row(session, 1, 1));
    session.Click(TransferUi::Button(session, 1));
    CHECK(ui.inTarget == std::array<bool, 5>{true, false, false, false, false});
}

TEST_CASE("A double click or Enter moves a row across, and a drag carries it to the other list")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TransferUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.DoubleClick(TransferUi::Row(session, 0, 1));  // Banana
    CHECK(ui.inTarget == std::array<bool, 5>{false, true, false, false, false});
    session.Click(TransferUi::Row(session, 0, 0));  // Apple; source rows: Apple, Cherry, Date, Elderberry
    session.KeyPress(ImGuiKey_DownArrow);           // Cherry is skipped: Date
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.inTarget == std::array<bool, 5>{false, true, false, true, false});
    session.Drag({TransferUi::Row(session, 0, 0), TransferUi::Row(session, 0, 2), TransferUi::Row(session, 1, 2)}, 6);
    session.Frames(2);
    CHECK(ui.inTarget == std::array<bool, 5>{true, true, false, true, false});
    // And back: target rows Apple, Banana, Date; Banana is dragged into the source list.
    session.Drag({TransferUi::Row(session, 1, 1), TransferUi::Row(session, 1, 2), TransferUi::Row(session, 0, 1)}, 6);
    session.Frames(2);
    CHECK(ui.inTarget == std::array<bool, 5>{true, false, false, true, false});
}

TEST_CASE("A read-only transfer list or one whose items are loading moves nothing; missing entries stay")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TransferUi ui;
    ui.options.readOnly = true;
    std::array<bool, 2> shortFlags = {};
    session.SetUi([&] {
        ui.Ui(session);
        facet::TransferList("short", shortFlags, kFruit, {.searchable = false, .visibleRows = 5});
        session.Track("short");
    });
    session.Frames(2);
    session.DoubleClick(TransferUi::Row(session, 0, 0));
    session.Click(TransferUi::Row(session, 0, 1));
    session.Click(TransferUi::Button(session, 0));
    CHECK(ui.inTarget == std::array<bool, 5>{});
    ui.options.readOnly = false;
    ui.options.state = facet::DataState::Loading;
    session.Frames(2);
    session.DoubleClick(TransferUi::Row(session, 0, 0));
    CHECK(ui.inTarget == std::array<bool, 5>{});
    // Elderberry has no entry in the short flags: a double click leaves it where it is.
    const ImRect rect = session.ItemRect("short");
    session.DoubleClick(ImVec2(rect.Min.x + rect.GetWidth() * 0.2f, BoxRowCenter(rect, 5, 4).y));
    CHECK(shortFlags == std::array<bool, 2>{});
}

TEST_CASE("Tab from a transfer list reaches Add, and a row dragged back after that returns")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TransferUi ui;
    ui.options.searchable = true;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(TransferUi::Row(session, 0, 0));  // Apple
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.inTarget == std::array<bool, 5>{true, false, false, false, false});
    session.Drag({TransferUi::Row(session, 1, 0), TransferUi::Row(session, 1, 1), TransferUi::Row(session, 0, 1)}, 6);
    session.Frames(2);
    CHECK(ui.inTarget == std::array<bool, 5>{false, false, false, false, false});
}

TEST_CASE("A slow drag from an unselected transfer row carries that row alone, not a box selection")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    TransferUi ui;
    ui.options.searchable = true;
    ui.options.sourceTitle = "Available";
    ui.options.targetTitle = "Chosen";
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.DoubleClick(TransferUi::Row(session, 0, 1));
    CHECK(ui.inTarget == std::array<bool, 5>{false, true, false, false, false});
    session.Click(TransferUi::Row(session, 0, 0));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.inTarget == std::array<bool, 5>{true, true, false, false, false});
    session.DragAndHold({TransferUi::Row(session, 1, 0), TransferUi::Row(session, 1, 1), TransferUi::Row(session, 0, 1)}, 15, 12);
    session.Frames(2);
    CHECK(ui.inTarget == std::array<bool, 5>{false, true, false, false, false});
}

TEST_CASE("A list box shows its chosen row the first time it is drawn")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int index = 5000;
    session.SetUi([&] {
        facet::ListBox("Long", &index, 10000, &NumberedOption, nullptr, {.visibleRows = 5});
        session.Track("long");
    });
    session.Frames(3);
    session.Click(BoxRowCenter(session.ItemRect("long"), 5, 2));
    CHECK(index > 4990);
    CHECK(index < 5010);
}

TEST_CASE("A multi dropdown and a searchable checklist also match the detail when asked")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool multi[4] = {};
    bool checks[4] = {};
    PopupProbe popup;
    session.SetUi([&] {
        facet::MultiDropdown("Multi", multi, kAccounts, {.searchable = true, .matchDetailAndGroup = true});
        session.Track("multi");
        popup.Record("Multi");
        facet::SearchableChecklist("Checks", checks, kAccounts, {.visibleRows = 6, .matchDetail = true});
        session.Track("checks");
    });
    session.Frame();
    session.Click(session.ItemCenter("multi"));
    session.Frames(2);
    REQUIRE(popup.open);
    session.Type("z4");
    session.Frame();
    session.KeyPress(ImGuiKey_Enter);
    CHECK(multi[3]);
    CHECK_FALSE(multi[0]);
    session.KeyPress(ImGuiKey_Escape);

    // The checklist: the filter field sits between the label line and the frame. With the login
    // typed, the select-all row checks the one item it matched.
    const ImRect rect = session.ItemRect("checks");
    session.Click(ImVec2(rect.GetCenter().x, BoxRowCenter(rect, 6, 0).y - fi::ListRowHeight(facet::ControlSize::Regular)));
    session.Type("z2");
    session.Frame();
    session.Click(BoxRowCenter(rect, 6, 0));
    CHECK(checks[1]);
    CHECK_FALSE(checks[0]);
    CHECK_FALSE(checks[2]);
    CHECK_FALSE(checks[3]);
}
