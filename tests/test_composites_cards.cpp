// Behaviour of the inventory, card and people composites and the public drag and drop calls
// (InventoryGrid, InventoryTile, InventorySlot, InventoryDetailCard, MediaCard, UserChip,
// ProfileSwitcher, BeginDragSource and BeginDropTarget). The drag and drop core is tested in
// tests/test_drag_drop.cpp.
//
// One test case per behaviour; docs/writing-a-widget.md describes the pattern. The API checks are in
// tests/test_api_composites_cards.cpp. The inventory tests run one bag model: a grid of slots and
// one equipment slot, to which every returned InventoryResult is applied as an application would.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <facet/facet.h>

#include "internal/drag_drop.h"
#include "internal/focus.h"
#include "internal/popup_host.h"
#include "support/session.h"

namespace
{

namespace fi = facet::internal;
using facet::InventoryAction;
using facet::InventoryItem;
using facet::InventoryResult;

// A bag: the grid's slots and one equipment slot, with the results applied to them.
struct Bag
{
    std::vector<InventoryItem> slots;
    InventoryItem equip;
    int selected = -1;
    InventoryResult last;
    int actions = 0;
    ImGuiID gridId = 0;
    ImGuiID slotId = 0;
    facet::InventoryGridOptions options;
    bool withSlot = false;
    float width = 0.0f;      // > 0: ImGui::SetNextItemWidth before the grid
    bool dragging = false;   // an inventory drag was in progress at the end of the last frame

    InventoryItem* Place(ImGuiID owner, int index)
    {
        if (owner == gridId && index >= 0 && index < static_cast<int>(slots.size()))
            return &slots[static_cast<std::size_t>(index)];
        if (owner == slotId && slotId != 0)
            return &equip;
        return nullptr;
    }

    void Apply(const InventoryResult& r, ImGuiID target)
    {
        if (r.action == InventoryAction::None)
            return;
        last = r;
        ++actions;
        InventoryItem* from = Place(r.source, r.from);
        InventoryItem* to = Place(target, r.to);
        if (from == nullptr || to == nullptr)
            return;
        switch (r.action)
        {
        case InventoryAction::Moved:
            *to = *from;
            *from = {};
            break;
        case InventoryAction::Swapped:
            std::swap(*to, *from);
            break;
        case InventoryAction::Merged:
            to->count += r.count;
            from->count -= r.count;
            if (from->count <= 0)
                *from = {};
            break;
        case InventoryAction::Split:
            *to = *from;
            to->count = r.count;
            from->count -= r.count;
            break;
        default:
            break;
        }
    }

    void Ui(facet::test::Session& session)
    {
        ImGui::Button("before");
        session.Track("before");
        gridId = ImGui::GetID("bag");
        if (width > 0.0f)
            ImGui::SetNextItemWidth(width);
        const InventoryResult r = facet::InventoryGrid("bag", &selected, slots, options);
        session.Track("grid");
        Apply(r, gridId);
        if (withSlot)
        {
            slotId = ImGui::GetID("Slot");
            const InventoryResult s = facet::InventorySlot("Slot", equip);
            session.Track("slot");
            Apply(s, slotId);
        }
        dragging = fi::DragDropActive(facet::kInventoryPayloadType, nullptr);
    }

    // The center of slot `index` of the grid at scale 1 (slot 64, gap 4).
    static ImVec2 Tile(const facet::test::Session& session, int index, int columns)
    {
        const ImRect rect = session.ItemRect("grid");
        const float outset = fi::FocusRingOutset();
        const float pitch = facet::Px(64.0f) + facet::Px(4.0f);
        const float x = rect.Min.x + outset + static_cast<float>(index % columns) * pitch + facet::Px(32.0f);
        const float y = rect.Min.y + outset + static_cast<float>(index / columns) * pitch + facet::Px(32.0f);
        return ImVec2(x, y);
    }
};

InventoryItem Item(const char* label, int count = 1, std::uint32_t key = 0, int maxStack = 0, bool locked = false)
{
    InventoryItem item;
    item.label = label;
    item.icon = facet::Icon("file");
    item.count = count;
    item.stackKey = key;
    item.maxStack = maxStack;
    item.locked = locked;
    return item;
}

[[maybe_unused]] Bag SixSlots()
{
    Bag bag;
    bag.slots = {Item("Item 1", 4, 7), Item("Item 2"), {}, Item("Item 3", 2, 7, 10), {}, Item("Item 4", 1, 0, 0, true)};
    bag.options.columns = 3;
    return bag;
}

[[maybe_unused]] std::string LabelOf(const InventoryItem& item)
{
    return item.label != nullptr ? std::string(item.label) : std::string();
}

// The light theme with a ring color nothing else draws: the focus ring and the accent outline of a
// selected tile (both colors.focusRing) are then the only vertices in it.
void SetInventoryProbeTheme()
{
    facet::Theme theme = facet::Theme::Light();
    theme.colors.focusRing = facet::Rgb(0xFF00FF);
    facet::SetTheme(theme, false);
}

struct InventoryThemeGuard
{
    ~InventoryThemeGuard() { facet::SetTheme(facet::Theme::Light(), false); }
};

// The vertices in the RGB of `color` (alpha above 0) drawn this frame inside `tile` (grown by half a
// pixel), relative to its top left corner and sorted, so two strokes of the same geometry in two
// tiles compare equal.
std::vector<ImVec2> InventoryStrokeVertices(ImU32 color, const ImRect& tile)
{
    std::vector<ImVec2> found;
    ImRect grown = tile;
    grown.Expand(0.5f);
    for (const ImDrawList* list : ImGui::GetDrawData()->CmdLists)
        for (const ImDrawVert& v : list->VtxBuffer)
            if ((v.col & ~IM_COL32_A_MASK) == (color & ~IM_COL32_A_MASK) && (v.col & IM_COL32_A_MASK) != 0 &&
                grown.Contains(v.pos))
                found.emplace_back(v.pos.x - tile.Min.x, v.pos.y - tile.Min.y);
    std::sort(found.begin(), found.end(), [](const ImVec2& a, const ImVec2& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    return found;
}

// Whether two sorted vertex sets are the same within a hundredth of a pixel.
bool InventorySameStroke(const std::vector<ImVec2>& a, const std::vector<ImVec2>& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::fabs(a[i].x - b[i].x) > 0.01f || std::fabs(a[i].y - b[i].y) > 0.01f)
            return false;
    return true;
}

} // namespace

// ---- InventoryTile ------------------------------------------------------------------------------

TEST_CASE("Inventory tile: a click, Space and Enter activate it, and it is a Tab stop")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int presses = 0;
    const InventoryItem item = Item("Item 1", 3);
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        if (facet::InventoryTile("tile", item))
            ++presses;
        session.Track("tile");
    });
    session.Frame();
    session.Click(session.ItemCenter("tile"));
    CHECK(presses == 1);
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("tile"));
    session.KeyPress(ImGuiKey_Space);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(presses == 3);
}

TEST_CASE("Inventory tile: the tile is a square of the slot size at every scale, long titles included")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const InventoryItem item = Item("A title that is far too long for one slot", 12);
    for (const float scale : {0.75f, 1.0f, 2.0f})
    {
        facet::SetUiScale(scale);
        session.SetUi([&] {
            (void)facet::InventoryTile("tile", item);
            session.Track("tile");
            (void)facet::InventoryTile("small", item, {.slotSize = 40.0f});
            session.Track("small");
        });
        session.Frames(2);
        INFO("scale " << scale);
        CHECK(session.ItemRect("tile").GetWidth() == doctest::Approx(facet::Px(64.0f)));
        CHECK(session.ItemRect("tile").GetHeight() == doctest::Approx(facet::Px(64.0f)));
        CHECK(session.ItemRect("small").GetWidth() == doctest::Approx(facet::Px(40.0f)));
    }
    facet::SetUiScale(1.0f);
}

TEST_CASE("Inventory tile: a disabled tile does not activate and a locked one starts no drag")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int presses = 0;
    const InventoryItem locked = Item("Item 1", 1, 0, 0, true);
    const InventoryItem plain = Item("Item 2");
    bool dragging = false;
    session.SetUi([&] {
        ImGui::BeginDisabled();
        if (facet::InventoryTile("off", plain))
            ++presses;
        session.Track("off");
        ImGui::EndDisabled();
        (void)facet::InventoryTile("locked", locked);
        session.Track("locked");
        dragging = fi::DragDropActive(nullptr, nullptr);
    });
    session.Frame();
    session.Click(session.ItemCenter("off"));
    CHECK(presses == 0);
    const ImVec2 from = session.ItemCenter("locked");
    session.MouseMove(from);
    session.MouseDown();
    session.MouseMove(ImVec2(from.x + 40.0f, from.y + 40.0f));
    session.Frames(2);
    CHECK_FALSE(dragging);
    session.MouseUp();
}

// ---- InventoryGrid ------------------------------------------------------------------------------

TEST_CASE("Inventory grid: the columns fit the width, reflow when it changes, and the tiles keep the slot size")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    bag.options.columns = 0;
    bag.width = 600.0f;
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    const float outset = fi::FocusRingOutset();
    // Six slots in one row at 600 pixels.
    CHECK(session.ItemRect("grid").GetWidth() == doctest::Approx(6.0f * 68.0f - 4.0f + outset * 2.0f));
    // At 160 pixels two columns: slot 2 is the first of the second row.
    bag.width = 160.0f;
    session.Frames(2);
    CHECK(session.ItemRect("grid").GetWidth() == doctest::Approx(2.0f * 68.0f - 4.0f + outset * 2.0f));
    session.Click(Bag::Tile(session, 2, 2));
    CHECK(bag.selected == 2);
    // Narrower than one slot: one column, and the tiles shrink to the width.
    bag.width = 40.0f;
    session.Frames(2);
    CHECK(session.ItemRect("grid").GetWidth() == doctest::Approx(40.0f));
}

TEST_CASE("Inventory grid: a set height bounds the grid and the rows scroll inside it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    bag.options.columns = 2;
    bag.width = 600.0f;
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    // Three rows of two: the rows the slots need.
    const float full = session.ItemRect("grid").GetHeight();
    CHECK(full > 2.0f * 68.0f);
    // A height of one and a half rows bounds it; a height above the rows changes nothing.
    bag.options.height = 100.0f;
    session.Frames(2);
    CHECK(session.ItemRect("grid").GetHeight() == doctest::Approx(facet::Px(100.0f)));
    bag.options.height = 2000.0f;
    session.Frames(2);
    CHECK(session.ItemRect("grid").GetHeight() == doctest::Approx(full));
    // Below one row it keeps one row.
    bag.options.height = 10.0f;
    session.Frames(2);
    CHECK(session.ItemRect("grid").GetHeight() >= 64.0f);
}

TEST_CASE("Inventory grid: no slots show the empty state, one slot is one tile")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag;
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    CHECK(session.ItemRect("grid").GetHeight() > 0.0f);
    session.Click(session.ItemCenter("grid"));
    CHECK(bag.selected == -1);
    bag.slots = {Item("Item 1")};
    session.Seconds(0.5f);  // so the next click is not a double click
    session.Click(Bag::Tile(session, 0, 1));
    CHECK(bag.selected == 0);
    CHECK(bag.actions == 0);
}

TEST_CASE("Inventory grid: ten thousand slots draw what a hundred draw")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag;
    bag.options.columns = 8;
    bag.slots.assign(100, Item("Item", 2));
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(3);
    const ImDrawData* data = ImGui::GetDrawData();
    const int few = data != nullptr ? data->TotalVtxCount : 0;
    bag.slots.assign(10000, Item("Item", 2));
    session.Frames(3);
    data = ImGui::GetDrawData();
    const int many = data != nullptr ? data->TotalVtxCount : 0;
    REQUIRE(few > 0);
    // The same rows are visible; only the scroll bar thumb may differ.
    CHECK(std::abs(many - few) < few / 10);
}

TEST_CASE("Inventory grid: a click, Ctrl+click and Shift+click select, and *selected follows the focused slot")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    session.Click(Bag::Tile(session, 0, 3));
    CHECK(bag.selected == 0);
    session.KeyDown(ImGuiMod_Ctrl);
    session.Click(Bag::Tile(session, 2, 3));
    session.KeyUp(ImGuiMod_Ctrl);
    CHECK(bag.selected == 2);
    session.KeyDown(ImGuiMod_Shift);
    session.Click(Bag::Tile(session, 4, 3));
    session.KeyUp(ImGuiMod_Shift);
    CHECK(bag.selected == 4);
    // The caller sets the selection: the grid takes it.
    bag.selected = 1;
    session.Frames(2);
    CHECK(bag.selected == 1);
    CHECK(bag.actions == 0);
}

TEST_CASE("Inventory grid: the arrow keys move the selection in two dimensions, Enter and a double click activate")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    session.Click(Bag::Tile(session, 0, 3));
    session.KeyPress(ImGuiKey_RightArrow);
    CHECK(bag.selected == 1);
    session.KeyPress(ImGuiKey_DownArrow);
    CHECK(bag.selected == 4);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(bag.last.action == InventoryAction::Activated);
    CHECK(bag.last.to == 4);
    session.DoubleClick(Bag::Tile(session, 1, 3));
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Activated);
    CHECK(bag.last.to == 1);
}

TEST_CASE("Inventory grid: a clicked slot is selected by fill and a hairline accent outline, never a ring")
{
    InventoryThemeGuard guard;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SetInventoryProbeTheme();
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    const auto tileRect = [&](int index) {
        const ImVec2 center = Bag::Tile(session, index, 3);
        const float half = facet::Px(32.0f);
        return ImRect(center.x - half, center.y - half, center.x + half, center.y + half);
    };
    const ImU32 accent = facet::ToU32(facet::T().colors.focusRing);
    const ImU32 boundary = facet::ToU32(facet::T().colors.controlBorder);
    // An empty slot clicked: selected, with the accent outline in the geometry of the quiet outline
    // of the other empty slot, so the state changed the color and not the width.
    session.Click(Bag::Tile(session, 4, 3));
    session.MouseMove(ImVec2(2.0f, 2.0f));
    session.Frames(3);
    REQUIRE(bag.selected == 4);
    CHECK_FALSE(fi::KeyboardModality());
    const std::vector<ImVec2> selectedOutline = InventoryStrokeVertices(accent, tileRect(4));
    const std::vector<ImVec2> restOutline = InventoryStrokeVertices(boundary, tileRect(2));
    REQUIRE_FALSE(selectedOutline.empty());
    CHECK(InventorySameStroke(selectedOutline, restOutline));
    CHECK(InventoryStrokeVertices(accent, tileRect(2)).empty());
    // An arrow key moves the selection and turns the keyboard modality on: now the ring shows inside
    // the focused tile, as geometry beyond its outline (after the ring of the slot it left faded out).
    session.KeyPress(ImGuiKey_LeftArrow);
    session.Frames(12);
    REQUIRE(bag.selected == 3);
    CHECK(fi::KeyboardModality());
    CHECK(InventoryStrokeVertices(accent, tileRect(3)).size() > selectedOutline.size());
}

TEST_CASE("Inventory slot: a click draws no ring, Tab draws it inside the slot")
{
    InventoryThemeGuard guard;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SetInventoryProbeTheme();
    const InventoryItem empty;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        (void)facet::InventorySlot("Slot", empty);
        session.Track("slot");
    });
    session.Frames(2);
    const ImU32 accent = facet::ToU32(facet::T().colors.focusRing);
    session.Click(session.ItemCenter("slot"));
    session.Frames(3);
    const ImRect slot = session.ItemRect("slot");
    CHECK(InventoryStrokeVertices(accent, slot).empty());
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.Frames(3);
    REQUIRE(ImGui::GetFocusID() == session.ItemId("slot"));
    // Every ring vertex lies inside the slot: the ring never reaches past it.
    const std::vector<ImVec2> inside = InventoryStrokeVertices(accent, slot);
    const std::vector<ImVec2> anywhere = InventoryStrokeVertices(accent, ImRect(-1.0e4f, -1.0e4f, 1.0e4f, 1.0e4f));
    CHECK_FALSE(inside.empty());
    CHECK(inside.size() == anywhere.size());
}

TEST_CASE("Inventory grid: Alt+arrow moves the focused item to an empty slot, swaps, and refuses a locked slot")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    // Item 2 (slot 1) to the empty slot 2; the selection and the focus go with it.
    session.Click(Bag::Tile(session, 1, 3));
    session.KeyPress(ImGuiMod_Alt | ImGuiKey_RightArrow);
    CHECK(bag.last.action == InventoryAction::Moved);
    CHECK(LabelOf(bag.slots[2]) == "Item 2");
    CHECK(bag.slots[1].label == nullptr);
    CHECK(bag.selected == 2);
    // Slot 5 below is locked: nothing moves.
    const int before = bag.actions;
    session.KeyPress(ImGuiMod_Alt | ImGuiKey_DownArrow);
    CHECK(bag.actions == before);
    // Back to the empty slot 1, then a swap with Item 1 in slot 0.
    session.KeyPress(ImGuiMod_Alt | ImGuiKey_LeftArrow);
    session.KeyPress(ImGuiMod_Alt | ImGuiKey_LeftArrow);
    CHECK(bag.last.action == InventoryAction::Swapped);
    CHECK(LabelOf(bag.slots[0]) == "Item 2");
    CHECK(LabelOf(bag.slots[1]) == "Item 1");
}

TEST_CASE("Inventory grid: Ctrl+arrow moves only the focus, and Ctrl+Space adds the focused slot")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    // Item 1 in slot 0 is selected; Ctrl+Right focuses slot 1 (Item 2) and moves no item.
    session.Click(Bag::Tile(session, 0, 3));
    const int before = bag.actions;
    session.KeyPress(ImGuiMod_Ctrl | ImGuiKey_RightArrow);
    CHECK(bag.actions == before);
    CHECK(LabelOf(bag.slots[0]) == "Item 1");
    CHECK(LabelOf(bag.slots[1]) == "Item 2");
    CHECK(bag.selected == 0);
    // Ctrl+Space selects the focused slot as well: *selected is now the focused selected slot.
    // Ctrl goes down first, as a hand presses it: while no modifier is held the tile owns Space
    // for the keyboard pick-up.
    session.KeyDown(ImGuiMod_Ctrl);
    session.Frames(2);
    session.KeyPress(ImGuiKey_Space);
    session.KeyUp(ImGuiMod_Ctrl);
    CHECK(bag.selected == 1);
    CHECK(bag.actions == before);
}

TEST_CASE("Inventory grid: a pointer drag moves, swaps and merges, and Shift splits half a stack")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    // Item 2 onto the empty slot 4.
    session.Drag({Bag::Tile(session, 1, 3), Bag::Tile(session, 2, 3), Bag::Tile(session, 4, 3)}, 6);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Moved);
    CHECK(bag.last.from == 1);
    CHECK(bag.last.to == 4);
    CHECK(LabelOf(bag.slots[4]) == "Item 2");
    // Item 1 (4 of key 7) onto Item 3 (2 of key 7, at most 10): all four merge.
    session.Drag({Bag::Tile(session, 0, 3), Bag::Tile(session, 1, 3), Bag::Tile(session, 3, 3)}, 6);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Merged);
    CHECK(bag.last.count == 4);
    CHECK(bag.slots[3].count == 6);
    CHECK(bag.slots[0].label == nullptr);
    // Item 3 onto Item 2: a swap.
    session.Drag({Bag::Tile(session, 3, 3), Bag::Tile(session, 4, 3)}, 6);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Swapped);
    CHECK(LabelOf(bag.slots[4]) == "Item 3");
    // Shift held: half of the six onto the empty slot 0.
    session.KeyDown(ImGuiMod_Shift);
    session.Drag({Bag::Tile(session, 4, 3), Bag::Tile(session, 1, 3), Bag::Tile(session, 0, 3)}, 6);
    session.KeyUp(ImGuiMod_Shift);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Split);
    CHECK(bag.last.count == 3);
    CHECK(bag.slots[0].count == 3);
    CHECK(bag.slots[4].count == 3);
}

TEST_CASE("Inventory grid: a locked slot refuses a drop, and Escape cancels a pointer drag")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    session.Drag({Bag::Tile(session, 1, 3), Bag::Tile(session, 4, 3), Bag::Tile(session, 5, 3)}, 6);
    session.Frames(2);
    CHECK(bag.actions == 0);
    session.MouseMove(Bag::Tile(session, 1, 3));
    session.MouseDown();
    session.MouseMove(Bag::Tile(session, 2, 3));
    session.Frames(2);
    CHECK(bag.dragging);
    session.KeyPress(ImGuiKey_Escape);
    session.MouseUp();
    session.Frames(2);
    CHECK(bag.actions == 0);
    CHECK(LabelOf(bag.slots[1]) == "Item 2");
}

TEST_CASE("Inventory grid: Space picks a slot up for a keyboard drag, the arrows carry it, Space drops, Escape puts it back")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    session.Click(Bag::Tile(session, 1, 3));
    session.KeyPress(ImGuiKey_Space);
    CHECK(bag.dragging);
    session.KeyPress(ImGuiKey_RightArrow);
    session.KeyPress(ImGuiKey_Escape);
    session.Frames(2);
    CHECK(bag.actions == 0);
    CHECK_FALSE(bag.dragging);
    // Again, and drop it one slot to the right (the empty slot 2).
    session.KeyPress(ImGuiKey_Space);
    session.KeyPress(ImGuiKey_RightArrow);
    session.KeyPress(ImGuiKey_Space);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Moved);
    CHECK(bag.last.from == 1);
    CHECK(bag.last.to == 2);
    CHECK(bag.selected == 2);
}

TEST_CASE("Inventory grid: read-only shows the selection and writes nothing, starts no drag and accepts no drop")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    bag.selected = 0;
    bag.options.readOnly = true;
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    session.Click(Bag::Tile(session, 2, 3));
    CHECK(bag.selected == 0);
    session.Drag({Bag::Tile(session, 1, 3), Bag::Tile(session, 2, 3)}, 6);
    session.Frames(2);
    CHECK(bag.actions == 0);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(bag.actions == 0);
}

TEST_CASE("Inventory grid: while loading or failed the slots take no input")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    for (const facet::DataState state : {facet::DataState::Loading, facet::DataState::Error})
    {
        bag.options.state = state;
        session.SetUi([&] { bag.Ui(session); });
        session.Frames(2);
        CHECK(session.ItemRect("grid").GetHeight() > 0.0f);
        session.Click(session.ItemCenter("grid"));
        CHECK(bag.selected == -1);
    }
}

// ---- InventorySlot ------------------------------------------------------------------------------

TEST_CASE("Inventory slot: Enter and a double click activate it, a single click does not")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const InventoryItem item = Item("Item 1");
    InventoryResult last;
    int actions = 0;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        const InventoryResult r = facet::InventorySlot("Slot", item);
        session.Track("slot");
        if (r.action != InventoryAction::None)
        {
            last = r;
            ++actions;
        }
    });
    session.Frame();
    session.Click(session.ItemCenter("slot"));
    CHECK(actions == 0);
    // After a click the first Tab only shows the focus.
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(actions == 1);
    CHECK(last.action == InventoryAction::Activated);
    CHECK(last.source == session.ItemId("slot"));
    session.DoubleClick(session.ItemCenter("slot"));
    session.Frames(2);
    CHECK(actions == 2);
}

TEST_CASE("Inventory grid and slot: items move from the grid into a slot and back, by pointer and keyboard")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Bag bag = SixSlots();
    bag.withSlot = true;
    session.SetUi([&] { bag.Ui(session); });
    session.Frames(2);
    // Item 2 into the empty equipment slot.
    session.Drag({Bag::Tile(session, 1, 3), session.ItemCenter("slot")}, 8);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Moved);
    CHECK(bag.last.source == bag.gridId);
    CHECK(bag.last.to == -1);
    CHECK(LabelOf(bag.equip) == "Item 2");
    // Back by keyboard: Space on the focused slot, Up into the grid (onto Item 3 in slot 3), Right to the empty slot 4, Space.
    session.Click(session.ItemCenter("slot"));
    session.KeyPress(ImGuiKey_Space);
    REQUIRE(bag.dragging);
    session.KeyPress(ImGuiKey_UpArrow);
    session.KeyPress(ImGuiKey_RightArrow);
    session.KeyPress(ImGuiKey_Space);
    session.Frames(2);
    CHECK(bag.last.action == InventoryAction::Moved);
    CHECK(bag.last.source == bag.slotId);
    CHECK(bag.last.to == 4);
    CHECK(LabelOf(bag.slots[4]) == "Item 2");
    CHECK(bag.equip.label == nullptr);
}

// ---- InventoryDetailCard ------------------------------------------------------------------------

TEST_CASE("Inventory detail card: the actions are Tab stops and the activated one is returned")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    static const facet::InventoryStat stats[] = {{"Stat 1", 4.0, 3.0}, {"Stat 2", 2.0, 5.0, true}, {"Stat 3", 1.0}};
    static const char* const tags[] = {"Tag 1", "Tag 2"};
    static const char* const actions[] = {"Action 1", "Action 2"};
    int pressed = -1;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        const int r = facet::InventoryDetailCard(
            "Item 1", facet::ImageHandle{},
            {.description = "Placeholder text", .stats = stats, .tags = tags, .actions = actions});
        session.Track("card");
        if (r >= 0)
            pressed = r;
    });
    session.Frames(2);
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Space);
    CHECK(pressed == 0);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(pressed == 1);
    CHECK(session.ItemRect("card").GetWidth() == doctest::Approx(facet::Px(256.0f)));
}

TEST_CASE("Inventory detail card and media card follow kFill and widths relative to the available width")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int checked = 0;
    session.SetUi([&] {
        using namespace facet;
        const auto fills = [&](float units, auto&& call) {
            const float expected = ImGui::GetContentRegionAvail().x + (units == kFill ? 0.0f : Px(units));
            call(units);
            CHECK(ImGui::GetItemRectSize().x == doctest::Approx(expected));
            ++checked;
        };
        for (const float units : {kFill, -10.0f})
        {
            fills(units, [](float w) { (void)InventoryDetailCard("Item", ImageHandle{}, {.width = w}); });
            fills(units, [](float w) { (void)MediaCard("Card", ImageHandle{}, {.width = w}); });
        }
    });
    session.Frame();
    CHECK(checked == 4);
}

// ---- MediaCard ----------------------------------------------------------------------------------

TEST_CASE("Media card: a click, Space and Enter activate it, and a narrow card puts the cover beside the text")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int presses = 0;
    static const char* const badges[] = {"Badge"};
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        if (facet::MediaCard("Title", facet::ImageHandle{}, {.description = "Placeholder text", .badges = badges}))
            ++presses;
        session.Track("wide");
        (void)facet::MediaCard("Narrow title", facet::ImageHandle{}, {.description = "Placeholder text", .width = 180.0f});
        session.Track("narrow");
    });
    session.Frames(2);
    session.Click(session.ItemCenter("wide"));
    CHECK(presses == 1);
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("wide"));
    session.KeyPress(ImGuiKey_Space);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(presses == 3);
    // The wide card's cover is 9/16 of its width, on top; the narrow card is a short row.
    CHECK(session.ItemRect("wide").GetHeight() > facet::Px(256.0f) * 0.5625f);
    CHECK(session.ItemRect("narrow").GetHeight() < session.ItemRect("wide").GetHeight());
    CHECK(session.ItemRect("narrow").GetWidth() == doctest::Approx(facet::Px(180.0f)));
}

// ---- UserChip -----------------------------------------------------------------------------------

TEST_CASE("User chip: it activates, compact is a circle of the control height, and a set width cuts the name")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int presses = 0;
    session.SetUi([&] {
        if (facet::UserChip("Profile 1", facet::ImageHandle{}, {.description = "Placeholder"}))
            ++presses;
        session.Track("chip");
        (void)facet::UserChip("Profile 2", facet::ImageHandle{},
                              {.showStatus = true, .status = facet::Tone::Success, .compact = true});
        session.Track("compact");
        ImGui::SetNextItemWidth(facet::Px(60.0f));
        (void)facet::UserChip("A name far too long for the chip", facet::ImageHandle{});
        session.Track("narrow");
    });
    session.Frames(2);
    session.Click(session.ItemCenter("chip"));
    CHECK(presses == 1);
    const ImRect compact = session.ItemRect("compact");
    CHECK(compact.GetWidth() == doctest::Approx(facet::ControlHeight(facet::ControlSize::Regular)));
    CHECK(compact.GetHeight() == doctest::Approx(compact.GetWidth()));
    CHECK(session.ItemRect("narrow").GetWidth() == doctest::Approx(facet::Px(60.0f)));
    CHECK(session.ItemRect("chip").GetHeight() > facet::ControlHeight(facet::ControlSize::Regular));
}

TEST_CASE("User chip: read-only it shows the account but never activates, takes no focus and keeps its look")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int presses = 0;
    session.SetUi([&] {
        ImGui::Button("before");
        session.Track("before");
        if (facet::UserChip("Profile 1", facet::ImageHandle{}, {.description = "Placeholder", .readOnly = true}))
            ++presses;
        session.Track("chip");
        ImGui::Button("after");
        session.Track("after");
        (void)facet::UserChip("Profile 1###button", facet::ImageHandle{}, {.description = "Placeholder"});
        session.Track("button");
    });
    session.Frames(2);
    // Without the pill it is narrower by the pill's padding at both ends: avatar and text only.
    CHECK(session.ItemRect("chip").GetWidth() < session.ItemRect("button").GetWidth() - facet::Px(4.0f));
    CHECK(session.ItemRect("chip").GetHeight() == doctest::Approx(session.ItemRect("button").GetHeight()));
    session.Click(session.ItemCenter("chip"));
    session.Frames(2);
    CHECK(presses == 0);
    // Tab goes from the button before it straight to the button after it.
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    session.Frames(2);
    CHECK(ImGui::GetCurrentContext()->NavId == session.ItemId("after"));
    // The pointer over it changes nothing about its look: no hover fill, no hand cursor.
    session.MouseMove(session.ItemCenter("chip"));
    session.Frames(3);
    CHECK(ImGui::GetMouseCursor() == ImGuiMouseCursor_Arrow);
}

// ---- ProfileSwitcher ----------------------------------------------------------------------------

namespace
{

struct Profiles
{
    facet::AvatarItem items[3] = {{"Profile 1", {}, "Placeholder"}, {"Profile 2"}, {"Profile 3"}};
    int current = 0;
    facet::ProfileSwitcherAction last = facet::ProfileSwitcherAction::None;
    int actions = 0;
    facet::ProfileSwitcherOptions options{.addLabel = "Add", .manageLabel = "Manage"};
    ImRect level;  // the open list's popup level in the last frame

    void Ui(facet::test::Session& session)
    {
        ImGui::Button("before");
        session.Track("before");
        const facet::ProfileSwitcherAction a = facet::ProfileSwitcher("profiles", &current, items, options);
        session.Track("switcher");
        ImGui::PushID("profiles");
        level = fi::PopupLevelRect(ImGui::GetID("##profiles"));
        ImGui::PopID();
        if (a != facet::ProfileSwitcherAction::None)
        {
            last = a;
            ++actions;
        }
    }
};

} // namespace

TEST_CASE("Profile switcher: Enter on the button opens the list, Down and Enter switch, and the focus returns to the button")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Profiles p;
    session.SetUi([&] { p.Ui(session); });
    session.Frame();
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    REQUIRE(ImGui::GetFocusID() == session.ItemId("switcher"));
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(6);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(12);
    CHECK(p.last == facet::ProfileSwitcherAction::Switched);
    CHECK(p.current == 1);
    CHECK(ImGui::GetFocusID() == session.ItemId("switcher"));
    // Escape closes without switching, and the focus comes back too.
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(6);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Escape);
    session.Frames(12);
    CHECK(p.current == 1);
    CHECK(p.actions == 1);
    CHECK(ImGui::GetFocusID() == session.ItemId("switcher"));
}

TEST_CASE("Profile switcher: a click on a row switches to it, and the focus goes back to the button")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Profiles p;
    session.SetUi([&] { p.Ui(session); });
    session.Frame();
    session.Click(session.ItemCenter("switcher"));
    session.Frames(8);
    REQUIRE(p.level.GetWidth() > 0.0f);
    // Rows start under the popover padding and the list's scroll area padding.
    const float top = p.level.Min.y + facet::Px(12.0f) + fi::FocusRingOutset();
    const float row = facet::Px(40.0f);
    session.Click(ImVec2(p.level.GetCenter().x, top + row * 2.5f));
    session.Frames(12);
    CHECK(p.current == 2);
    CHECK(p.last == facet::ProfileSwitcherAction::Switched);
    CHECK(ImGui::GetFocusID() == session.ItemId("switcher"));
}

TEST_CASE("Profile switcher: read-only opens the list but never switches")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Profiles p;
    p.options.readOnly = true;
    session.SetUi([&] { p.Ui(session); });
    session.Frame();
    session.Click(session.ItemCenter("switcher"));
    session.Frames(6);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(6);
    CHECK(p.current == 0);
    CHECK(p.actions == 0);
}

// ---- Public drag and drop -----------------------------------------------------------------------

namespace
{

struct DragUi
{
    int value = 7;
    int delivered = 0;
    int other = 0;
    int got = 0;
    bool dragging = false;

    void Ui(facet::test::Session& session)
    {
        ImGui::Button("source");
        session.Track("source");
        if (facet::BeginDragSource("test.item", &value, sizeof(value), {.previewText = "Item"}))
            facet::EndDragSource();
        ImGui::Dummy(ImVec2(10.0f, 40.0f));
        ImGui::Button("target");
        session.Track("target");
        if (facet::BeginDropTarget())
        {
            if (const ImGuiPayload* payload = facet::AcceptDrop("test.item"))
            {
                ++delivered;
                got = *static_cast<const int*>(payload->Data);
            }
            facet::EndDropTarget();
        }
        ImGui::Button("elsewhere");
        session.Track("elsewhere");
        if (facet::BeginDropTarget())
        {
            if (facet::AcceptDrop("test.other") != nullptr)
                ++other;
            facet::EndDropTarget();
        }
        dragging = fi::DragDropActive("test.item", nullptr);
    }
};

} // namespace

TEST_CASE("Public drag and drop: a pointer drag delivers to a target of its type and not to another type")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    DragUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Drag({session.ItemCenter("source"), session.ItemCenter("elsewhere")}, 8);
    session.Frames(2);
    CHECK(ui.other == 0);
    CHECK(ui.delivered == 0);
    session.Drag({session.ItemCenter("source"), session.ItemCenter("target")}, 8);
    session.Frames(2);
    CHECK(ui.delivered == 1);
    CHECK(ui.got == 7);
}

TEST_CASE("Public drag and drop: Ctrl+Space picks the focused source up and Space drops it on the target")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    DragUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("source"));
    session.KeyPress(ImGuiMod_Ctrl | ImGuiKey_Space);
    REQUIRE(ui.dragging);
    session.KeyPress(ImGuiKey_DownArrow);
    session.KeyPress(ImGuiKey_Space);
    session.Frames(2);
    CHECK(ui.delivered == 1);
}

TEST_CASE("Public drag and drop: content between BeginDragSource and EndDragSource stays out of the caller's window")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    int value = 1;
    ImVec2 cursorBefore;
    ImVec2 cursorAfter;
    bool open = false;
    session.SetUi([&] {
        ImGui::Button("source");
        session.Track("source");
        cursorBefore = ImGui::GetCursorScreenPos();
        if (facet::BeginDragSource("test.item", &value, sizeof(value)))
        {
            open = true;
            facet::StyledText("Extra preview text");
            facet::EndDragSource();
        }
        cursorAfter = ImGui::GetCursorScreenPos();
    });
    session.Frames(2);
    const ImVec2 from = session.ItemCenter("source");
    session.MouseMove(from);
    session.MouseDown();
    session.MouseMove(ImVec2(from.x + 30.0f, from.y + 60.0f));
    session.Frames(2);
    CHECK(open);
    CHECK(cursorAfter.x == cursorBefore.x);
    CHECK(cursorAfter.y == cursorBefore.y);
    session.MouseUp();
    session.Frames(2);
}
