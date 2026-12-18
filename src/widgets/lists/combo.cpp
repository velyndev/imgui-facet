// BeginCombo, ComboItem, ComboGroupHeader, ComboFilterText and EndCombo (lists.h): the field of a
// combo whose rows the caller submits.
//
// The field is the one of Dropdown (list_parts.h). The open list is a level of the popup host that
// takes the keyboard focus (the rows are the caller's items, so Dear ImGui's navigation moves between
// them), with a scroll area at most maxVisibleRows rows tall. ComboItem draws a row as the open
// lists of Dropdown do: the check slot, the icon, the label and the detail; ComboGroupHeader draws a
// group header as they do.
//
// A searchable combo puts the filter field of the searchable Dropdown (ListsFilterField) above the
// scroll area, in the level itself, so it never scrolls. The field keeps the keyboard and hands the
// list keys to the level, so the combo drives an active row over the ComboItems itself instead of
// Dear ImGui's navigation: the keys of a frame move it through the rows of the frame before (their
// enabled flags are kept), and EndCombo settles which row it is once every row of the frame is known
// (the selected row when the list opens, the first enabled row after the text changed). The rows
// are drawn into the second channel of a splitter, so EndCombo can still put the active row's fill
// under its content.
//
// ComboOptions::top draws the caller's own content in the same place, in the level under the filter
// field and above the scroll area.

#include "facet/widgets/lists.h"

#include <algorithm>

#include <imgui.h>
#include <imgui_internal.h>

#include "core/core_internal.h"
#include "facet/core/color.h"
#include "facet/core/draw.h"
#include "facet/core/scale.h"
#include "facet/core/text.h"
#include "facet/core/theme.h"
#include "internal/control.h"
#include "internal/focus.h"
#include "internal/item.h"
#include "internal/list_view.h"
#include "internal/popup_host.h"
#include "internal/scope_stack.h"
#include "internal/scroll.h"
#include "internal/state_storage.h"
#include "widgets/lists/list_parts.h"

namespace facet
{
namespace
{

constexpr int kComboDepth = 4;

// A ComboItem of the current frame of a searchable combo, for the active row.
struct ComboRowRecord
{
    ImRect fill;           // the row's fill rectangle (ListRowFillRect), screen pixels
    float press = 0.0f;    // item.pressAmount
    bool enabled = false;  // can be chosen
    bool selected = false; // drawn with the selected look
};

// How EndCombo settles the active row of a searchable combo.
enum class ComboResolve
{
    Keep,      // the active row stays, unless it is gone or disabled: then the first enabled row
    Selected,  // the list opened: the selected row, else the first enabled row
    First,     // the filter text changed: the first enabled row
};

struct ComboState
{
    int rowCount = 0;  // rows submitted while the list was last open, for its height
    // A searchable combo.
    int fullRows = 0;  // rows of the last frame whose filter text was empty: the height while filtering
    char filter[internal::kListsQueryCapacity] = {};
    int highlight = -1;            // the active row: the index of a ComboItem among the frame's ComboItems
    bool ring = false;             // the keys moved the active row: it shows the focus ring
    ImVector<bool> enabled;        // per ComboItem of the last frame: whether it can be chosen
    ImVector<ComboRowRecord> rows; // the ComboItems of the current frame
    ImDrawListSplitter splitter;   // channel 0: the active row's fill; channel 1: the rows
};

// An open combo between BeginCombo and EndCombo.
struct ComboFrame
{
    ImGuiID id = 0;
    ImGuiID level = 0;
    ComboState* state = nullptr;
    ControlSize size = ControlSize::Regular;
    bool opened = false;  // the list opened on this frame: the selected row takes the focus
    int rowCount = 0;
    int areaRows = 0;     // rows the scroll area was sized for on this frame
    int maxRows = 1;      // maxVisibleRows resolved
    // A searchable combo.
    bool searchable = false;
    bool input = false;        // keys and the pointer are read (not a capture)
    int items = 0;             // ComboItems submitted so far
    int activate = -1;         // the ComboItem Enter or Tab chose on this frame, -1 for none
    bool reveal = false;       // scroll the active row into view (the keys moved it)
    bool closeByKey = false;   // Escape in the filter field
    ComboResolve resolve = ComboResolve::Keep;
};

struct ComboStack
{
    ComboFrame frames[kComboDepth];
    int depth = 0;
};

ComboStack& Combos()
{
    static ComboStack stack;
    return stack;
}

// From ComboItem `from` (-1 for none), `steps` enabled ComboItems on in direction `dir` (+1 or -1)
// among `enabled`; from none the first step lands on the first (or last) enabled one. Stops at the
// ends.
int StepEnabled(const ImVector<bool>& enabled, int from, int dir, int steps)
{
    int at = from >= enabled.Size ? -1 : from;
    for (int step = 0; step < steps; ++step)
    {
        int i = at < 0 ? (dir > 0 ? 0 : enabled.Size - 1) : at + dir;
        while (i >= 0 && i < enabled.Size && !enabled[i])
            i += dir;
        if (i < 0 || i >= enabled.Size)
            break;
        at = i;
    }
    return at;
}

// The first enabled row of `rows`, -1 for none.
int FirstEnabled(const ImVector<ComboRowRecord>& rows)
{
    for (int i = 0; i < rows.Size; ++i)
        if (rows[i].enabled)
            return i;
    return -1;
}

bool IsBlankText(const char* text)
{
    for (; *text != '\0'; ++text)
        if (*text != ' ')
            return false;
    return true;
}

} // namespace

namespace internal
{

void ListsComboEndFrame()
{
    Combos().depth = 0;
}

} // namespace internal

bool BeginCombo(const char* label, const char* preview, const ComboOptions& options)
{
    using namespace internal;
    ImGuiWindow* window = ControlWindow();
    if (window == nullptr)
        return false;
    if (label == nullptr)
        label = "";
    const NextItemData next = TakeNextItemData();
    const ForcedItemRequest forced = TakeForcedItemState();
    const ImGuiID id = window->GetID(label);
    const ImGuiID level = ListsLevelId(id);
    const bool readOnly = options.readOnly || (next.itemFlags & ImGuiItemFlags_ReadOnly) != 0;
    const bool open = IsPopupLevelOpen(level);

    ListsFieldDesc field;
    field.size = options.size;
    field.width = options.width;
    field.next = &next;
    field.forced = &forced;
    field.icon = options.icon;
    field.text = preview != nullptr ? preview : GetStrings().select;
    field.secondaryText = preview == nullptr;
    field.open = open;
    field.readOnly = readOnly;
    field.error = options.error;
    field.helpText = options.helpText;
    const ListsFieldResult result = ListsField(id, label, field);
    const ItemState& item = result.item;

    const bool canOpen = !readOnly && !item.disabled && item.forced == ForcedItemState::None;
    bool openNow = canOpen && !open && result.openRequest;
    if (canOpen && !open && item.focused)
    {
        ImGui::SetKeyOwner(ImGuiKey_DownArrow, id);
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, ImGuiInputFlags_None, id))
            openNow = true;
    }
    const PopupAnchor anchor = ListsFieldAnchor(result.frame);
    PopupOptions popup;
    popup.takeFocus = true;
    if (openNow)
        OpenPopupLevel(level, anchor, popup);
    if (item.open)
        ForcePopupLevelOpen(level, anchor, popup);
    SetPopupLevelAnchor(level, anchor);

    ComboStack& combos = Combos();
    if (combos.depth >= kComboDepth)
    {
        ReportUsageError("BeginCombo nested deeper than %d; the list is not opened", kComboDepth);
        return false;
    }
    if (!BeginPopupLevel(level))
        return false;

    const Theme& theme = T();
    ComboState& state = GetState<ComboState>(id);
    const bool opened = openNow || item.open;
    const float areaWidth = std::max(1.0f, result.frame.GetWidth() - Px(theme.spacing.xs) * 2.0f);
    const int maxRows = std::max(1, options.maxVisibleRows > 0 ? options.maxVisibleRows : theme.list.popupRows);

    // The filter field sits in the level above the scroll area, so it does not scroll.
    const bool searchable = options.searchable;
    const bool input = !item.open;
    bool filterEdited = false;
    bool closeByKey = false;
    int activate = -1;
    bool reveal = false;
    if (searchable)
    {
        if (opened)
        {
            state.filter[0] = '\0';
            state.ring = KeyboardModality();
        }
        const ListsFilterResult filter =
            ListsFilterField(level, state.filter, sizeof(state.filter), options.size, areaWidth, opened, input);
        filterEdited = filter.edited;
        closeByKey = filter.escape;
        // The list keys the field handed to the level move the active row through the rows of the
        // last frame, or choose it.
        if (input && !opened)
        {
            const ImGuiInputFlags repeat = ImGuiInputFlags_Repeat;
            const int page = std::max(1, maxRows - 1);
            int target = state.highlight;
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, repeat, level))
                target = StepEnabled(state.enabled, target, 1, 1);
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, repeat, level))
                target = StepEnabled(state.enabled, target, -1, 1);
            if (ImGui::IsKeyPressed(ImGuiKey_PageDown, repeat, level))
                target = StepEnabled(state.enabled, target, 1, page);
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp, repeat, level))
                target = StepEnabled(state.enabled, target, -1, page);
            if (target != state.highlight)
            {
                state.highlight = target;
                state.ring = true;
                reveal = true;
            }
            const bool choose = ImGui::IsKeyPressed(ImGuiKey_Enter, ImGuiInputFlags_None, level) ||
                                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, ImGuiInputFlags_None, level) ||
                                ImGui::IsKeyPressed(ImGuiKey_Tab, ImGuiInputFlags_None, level);
            if (choose && state.highlight >= 0 && state.highlight < state.enabled.Size &&
                state.enabled[state.highlight])
                activate = state.highlight;
        }
    }

    // The caller's own content stands in the level above the scroll area as well, at the width of
    // the rows.
    if (options.top != nullptr)
    {
        ImGuiWindow* levelWindow = GImGui->CurrentWindow;
        const float right = levelWindow->DC.CursorPos.x + areaWidth;
        const float workMax = levelWindow->WorkRect.Max.x;
        const float contentMax = levelWindow->ContentRegionRect.Max.x;
        levelWindow->WorkRect.Max.x = right;
        levelWindow->ContentRegionRect.Max.x = right;
        ImGui::PushID("##facet.top");
        ImGui::BeginGroup();
        options.top(options.topUser);
        ImGui::EndGroup();
        ImGui::PopID();
        levelWindow->WorkRect.Max.x = workMax;
        levelWindow->ContentRegionRect.Max.x = contentMax;
    }

    // The rows scroll in an area at most maxVisibleRows rows tall, as tall as the rows submitted
    // while the list was last open; a searchable list keeps the height of its unfiltered rows.
    const int known = searchable ? state.fullRows : state.rowCount;
    const int rows = std::clamp(known > 0 ? known : maxRows, 1, maxRows);
    ScrollAreaDesc area;
    area.size = ImVec2(areaWidth, ListRowHeight(options.size) * static_cast<float>(rows) + FocusRingOutset() * 2.0f);
    area.fadeSurface = theme.colors.ElevatedSurface(2);
    // New filter text starts the rows at the top on this frame already, where the active row goes.
    if (filterEdited)
        ImGui::SetNextWindowScroll(ImVec2(-1.0f, 0.0f));
    if (!BeginScrollAreaCore("##facet.rows", area))
    {
        EndPopupLevel();
        return false;
    }
    ComboFrame& frame = combos.frames[combos.depth++];
    frame = ComboFrame();
    frame.id = id;
    frame.level = level;
    frame.state = &state;
    frame.size = ResolveControlSize(options.size);
    frame.opened = opened;
    frame.areaRows = rows;
    frame.maxRows = maxRows;
    frame.searchable = searchable;
    frame.input = input;
    frame.activate = activate;
    frame.reveal = reveal;
    frame.closeByKey = closeByKey;
    frame.resolve = opened ? ComboResolve::Selected : (filterEdited ? ComboResolve::First : ComboResolve::Keep);
    if (searchable)
    {
        state.rows.resize(0);
        ImDrawList* drawList = GImGui->CurrentWindow->DrawList;
        state.splitter.Split(drawList, 2);
        state.splitter.SetCurrentChannel(drawList, 1);
    }
    PushScope("BeginCombo");
    return true;
}

void EndCombo()
{
    using namespace internal;
    if (!PopScope("BeginCombo"))
        return;
    ComboStack& combos = Combos();
    if (combos.depth == 0)
        return;
    const ComboFrame frame = combos.frames[--combos.depth];
    ComboState& state = *frame.state;
    state.rowCount = frame.rowCount;
    ImGuiWindow* window = GImGui->CurrentWindow;
    const Theme& theme = T();
    const bool filtered = frame.searchable && !IsBlankText(state.filter);
    if (frame.searchable)
    {
        ImDrawList* drawList = window->DrawList;
        if (!filtered)
            state.fullRows = frame.rowCount;
        // Every row of the frame is known here: settle the active row and put its fill under it.
        int active = state.highlight;
        if (frame.resolve == ComboResolve::Selected)
        {
            active = -1;
            for (int i = 0; i < state.rows.Size && active < 0; ++i)
                if (state.rows[i].selected && state.rows[i].enabled)
                    active = i;
        }
        if (frame.resolve == ComboResolve::First || active < 0 || active >= state.rows.Size ||
            !state.rows[active].enabled)
            active = FirstEnabled(state.rows);
        state.highlight = active;
        state.splitter.SetCurrentChannel(drawList, 0);
        const float radius = Px(theme.radii.control);
        if (active >= 0 && !state.rows[active].selected)
        {
            ListRowLook look;
            look.highlighted = true;
            look.pressAmount = state.rows[active].press;
            DrawListRowFill(drawList, state.rows[active].fill, radius, look);
        }
        state.splitter.Merge(drawList);
        if (active >= 0 && state.ring && KeyboardModality())
            DrawFocusRingInside(drawList, state.rows[active].fill, radius);
        state.enabled.resize(state.rows.Size);
        for (int i = 0; i < state.rows.Size; ++i)
            state.enabled[i] = state.rows[i].enabled;
        // A filter that leaves no row shows why the list is empty.
        if (filtered && frame.items == 0)
            DrawListState(window->InnerRect, DataState::Ready, GetStrings().noResults, nullptr);
    }
    EndScrollAreaCore();
    // A list that opened with a guessed height (the first time, before its rows were counted) is
    // placed from that height on the next frame, which may put it above the field and then let it
    // change its height there, moving every row. It stays hidden for that frame instead, so it shows
    // only once it is placed at its real height and its rows never move under the pointer.
    const int wanted = std::clamp(frame.rowCount, 1, frame.maxRows);
    // Dear ImGui counts the hidden frames down at the start of Begin, before it decides whether the
    // window shows, so 2 hides exactly the next frame.
    if (frame.opened && frame.rowCount > 0 && !filtered && wanted != frame.areaRows)
        GImGui->CurrentWindow->HiddenFramesCannotSkipItems = 2;
    if (frame.closeByKey)
        ListsCloseByKey(frame.level);
    EndPopupLevel();
}

bool ComboItem(const char* label, bool selected, const ComboItemOptions& options)
{
    using namespace internal;
    ComboStack& combos = Combos();
    if (ImGui::GetCurrentContext() == nullptr)
        return false;
    if (combos.depth == 0)
    {
        ReportUsageError("ComboItem outside BeginCombo / EndCombo");
        return false;
    }
    if (label == nullptr)
        label = "";
    ComboFrame& frame = combos.frames[combos.depth - 1];
    ++frame.rowCount;
    const int ordinal = frame.items++;
    ImGuiWindow* window = GImGui->CurrentWindow;
    const Theme& theme = T();
    const float rowHeight = ListRowHeight(frame.size);
    const float width = std::max(1.0f, window->WorkRect.Max.x - window->DC.CursorPos.x);

    // Rows follow each other without the item spacing, as the rows of a list view do.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
    ItemOptions itemOptions;
    itemOptions.hitTarget = false;
    PushTextStyle(ControlTextStyle(frame.size));
    itemOptions.baseline = std::max(0.0f, (rowHeight - ImGui::GetFontSize()) * 0.5f);
    PopTextStyle();
    const ItemState item = ItemBehavior(window->GetID(label), ImVec2(width, rowHeight), itemOptions);
    ImGui::PopStyleVar();
    const ImRect fill = ListRowFillRect(item.rect);

    bool chosenByKey = false;
    if (frame.searchable)
    {
        // The filter field keeps the keyboard; the row under the pointer, a pressed row and a row
        // that took the focus some other way (Tab) become the active row.
        ComboState& state = *frame.state;
        const ImGuiIO& io = ImGui::GetIO();
        const bool moved = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f;
        if (frame.input && !item.disabled && ((item.hovered && moved) || item.activated || item.focused))
        {
            // A focused row draws its own focus ring.
            state.highlight = ordinal;
            state.ring = false;
            frame.resolve = ComboResolve::Keep;
        }
        ComboRowRecord record;
        record.fill = fill;
        record.press = item.pressAmount;
        record.enabled = !item.disabled;
        record.selected = selected;
        state.rows.push_back(record);
        if (frame.reveal && ordinal == state.highlight)
            ScrollAreaRevealRect(window, item.rect, ScrollAlign::Nearest);
        if (selected && frame.opened)
            ScrollAreaRevealRect(window, item.rect, ScrollAlign::Center, false);
        chosenByKey = frame.activate == ordinal && !item.disabled;
    }
    else if (selected && frame.opened)
    {
        ImGui::SetItemDefaultFocus();
        ScrollAreaRevealRect(window, item.rect, ScrollAlign::Center, false);
    }
    bool truncated = false;
    if (item.visible)
    {
        ImDrawList* drawList = window->DrawList;
        const float radius = Px(theme.radii.control);
        // The shared row look: the hover fill, and the selected fill on the chosen row with its check
        // mark, as in the list of a Dropdown. In a searchable list the active row carries the hover
        // fill (EndCombo draws it).
        ListRowLook rowLook;
        rowLook.hoverAmount = frame.searchable || IsScrollAreaScrolling(window) ? 0.0f : item.hoverAmount;
        rowLook.pressAmount = frame.searchable ? 0.0f : item.pressAmount;
        rowLook.selected = selected;
        rowLook.disabled = item.disabled;
        DrawListRowFill(drawList, fill, radius, rowLook);
        const float pad = Px(theme.spacing.sm);
        const ImRect content(item.rect.Min.x + pad, item.rect.Min.y, std::max(item.rect.Min.x + pad, item.rect.Max.x - pad),
                             item.rect.Max.y);
        ChoiceItem entry;
        entry.label = label;
        entry.icon = options.icon;
        entry.detail = options.detail;
        ListsRowLook look;
        look.checkSlot = true;
        look.selected = selected;
        if (frame.searchable)
        {
            look.query = frame.state->filter;
            look.matchDetail = true;
        }
        truncated = DrawListsRowContent(content, item, entry, look, frame.size);
        // Inside the row, after keyboard input only (item.focusAmount).
        DrawFocusRingInside(drawList, fill, radius, item.focusAmount);
    }
    CutTextTooltip(item, label, ImGui::FindRenderedTextEnd(label), truncated);
    if (!item.pressed && !chosenByKey)
        return false;
    if (item.keyboardPressed || chosenByKey)
        ListsCloseByKey(frame.level);
    else
        ClosePopupLevel(frame.level);
    return true;
}

void ComboGroupHeader(const char* group)
{
    using namespace internal;
    ComboStack& combos = Combos();
    if (ImGui::GetCurrentContext() == nullptr)
        return;
    if (combos.depth == 0)
    {
        ReportUsageError("ComboGroupHeader outside BeginCombo / EndCombo");
        return;
    }
    ComboFrame& frame = combos.frames[combos.depth - 1];
    ++frame.rowCount;
    ImGuiWindow* window = GImGui->CurrentWindow;
    const float rowHeight = ListRowHeight(frame.size);
    const float width = std::max(1.0f, window->WorkRect.Max.x - window->DC.CursorPos.x);
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect rect(pos.x, pos.y, pos.x + width, pos.y + rowHeight);
    // Space in the layout and nothing else: no item, so no hover, no click and no navigation stop.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
    ImGui::ItemSize(rect.GetSize());
    ImGui::PopStyleVar();
    if (!ImGui::IsRectVisible(rect.Min, rect.Max))
        return;
    const float pad = Px(T().spacing.sm);
    const ImRect content(rect.Min.x + pad, rect.Min.y, std::max(rect.Min.x + pad, rect.Max.x - pad), rect.Max.y);
    DrawListsHeader(content, group);
}

const char* ComboFilterText()
{
    if (ImGui::GetCurrentContext() == nullptr)
        return "";
    const ComboStack& combos = Combos();
    if (combos.depth == 0)
        return "";
    const ComboFrame& frame = combos.frames[combos.depth - 1];
    return frame.searchable ? frame.state->filter : "";
}

} // namespace facet
