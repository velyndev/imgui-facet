// BeginStack, StackSpacer, StackBreak and EndStack (layout.h): items in a column or a row with a
// gap token.
//
// The items are laid out by Dear ImGui itself: a vertical stack keeps the window's vertical layout
// with the gap as the vertical item spacing; a horizontal stack switches the window to Dear ImGui's
// horizontal layout type (as a menu bar does), so every item goes on the line after the previous
// one with the gap between them, and restores both at the End. Spacers and breaks split the items
// into runs. Each run is a group: the runs are placed along the main axis one after the other, and
// every spacer takes an equal share of the free space (the stack's set length less the runs and
// gaps); a break takes none. On the cross axis each run sits at the start, center or end of the
// stack's cross size by `align`; in a vertical stack, Stretch pushes the stack width as the item
// width, so fields fill it. A vertical stack also narrows the window's work rect to its width, so
// items that fill the available width stop at its edge.
//
// The sizes of the runs are known only once their items are submitted, so the layout takes two
// steps in one frame. A run is first placed where the sizes of the last frame put it (kept under
// the id). EndStack then works the layout out again from the sizes of this frame and moves what
// each run drew by the difference (popup_replay.h): its vertices, the clip rectangles pushed
// inside it, and the child windows begun inside it with all they drew. So a stack that is new, has
// a new id, or holds other content than a frame ago is drawn in its place in that same frame;
// while nothing changes the difference is zero and nothing moves. Runs start on whole pixels in
// both steps, so a moved run draws exactly what it draws once it is placed there. What the items
// of a moved run report in that frame (their rectangles, where the pointer hits them) is still the
// first placement. A run that leaves a channel split of the draw list open cannot be moved. In a
// stack that is new it is not drawn in that frame and appears, in its place, in the next; in a
// stack that was shown before it keeps the placement of the last frame for that one frame, so
// content that was on screen never blinks.
//
// A horizontal stack is a row of items (item.h): every item takes the width of its own content,
// also where a width is pushed around the stack (the control slot of a settings row), and its
// fields, which would each fill the available width, share what the other items leave of the row.
// So several controls fit side by side in one row. A field starts where the items before it end in
// this frame; what stands after it is known from the last frame only. A field that comes last in
// its row therefore needs nothing from the last frame and is right in the first. A row whose
// field took room that the items after it need (they changed, or nothing is known of them yet)
// is not shown in that frame: the picture of the frame before stands in its place, and a row
// without one is not drawn until the next frame (SettleRow). The whole stack is one group: the
// last item after EndStack.

#include "facet/widgets/layout.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <imgui.h>
#include <imgui_internal.h>

#include "core/core_internal.h"
#include "facet/core/scale.h"
#include "facet/core/theme.h"
#include "internal/control.h"
#include "internal/popup_replay.h"
#include "internal/scope_stack.h"
#include "internal/state_storage.h"
#include "widgets/layout/layout_internal.h"

namespace facet
{
namespace
{

// Runs of items between spacers and breaks that a stack measures; further spacers and breaks join
// their items to the last run.
constexpr int kStackRuns = 16;

// The run sizes of the last frame, under the stack's id.
struct StackMeasure
{
    float main[kStackRuns] = {};   // pixels along the main axis
    float cross[kStackRuns] = {};  // pixels across it
    int runs = 0;
    unsigned flex = 0;             // bit i: a spacer stands before run i (a break otherwise)
    int fills = 0;                 // a row: its fields (the items that share the rest of its length)
    float after[internal::kItemRowFields] = {};  // a row: per field, what stood after it that was no field
    float scale = 0.0f;
};

// One run of this frame: where it was placed and what it drew.
struct StackRun
{
    ImVec2 placed = {0.0f, 0.0f};  // where its group started, screen pixels
    internal::DrawSpan span;       // what it drew, the child windows begun inside it included
    bool flex = false;             // a spacer stands before it
};

struct StackEntry
{
    bool active = false;
    ImGuiID id = 0;
    ImGuiWindow* window = nullptr;
    bool horizontal = false;
    LayoutAlign align = LayoutAlign::Start;
    ImVec2 origin = {0.0f, 0.0f};
    float gap = 0.0f;
    float mainSize = 0.0f;       // pixels; 0 fits the runs
    float crossSize = 0.0f;      // pixels the runs were placed in (the last frame's, where it fits them)
    float setCross = 0.0f;       // pixels; the cross size that was set, 0 where it fits the runs
    float spacer = 0.0f;         // pixels each spacer took when the runs were placed
    float cursor = 0.0f;         // where the next run starts on the main axis (offset from origin)
    float lineEnd = 0.0f;        // a row: the screen x where it ends
    int run = 0;
    bool runOpen = false;
    bool known = false;          // the stack was measured in the last frame, at this scale
    int knownFills = 0;          // the fields it held then
    internal::DrawSpan span;     // everything the stack drew
    ImGuiLayoutType savedLayout = ImGuiLayoutType_Vertical;
    bool pushedWidth = false;
    internal::ItemRowState rowBefore;   // the row of items (item.h) this stack replaced or paused
    internal::LayoutWorkRect work;
    StackRun runs[kStackRuns];
    StackMeasure measured;       // this frame's sizes
};

struct StackStack
{
    StackEntry entries[internal::kScopeStackDepth];
    int depth = 0;
    int overflow = 0;
};

StackStack& Stacks()
{
    static StackStack stack;
    return stack;
}

float AlignShare(LayoutAlign align)
{
    switch (align)
    {
    case LayoutAlign::Center:
        return 0.5f;
    case LayoutAlign::End:
        return 1.0f;
    default:
        return 0.0f;
    }
}

// What each spacer takes of a stack `mainSize` long: an equal share of what the runs and the gaps
// between them leave. Nothing without a set length, and nothing in a row with fields, which take
// the free space themselves.
float SpacerShare(const StackMeasure& m, float gap, float mainSize)
{
    int spacers = 0;
    for (int i = 1; i < m.runs; ++i)
        spacers += (m.flex >> i) & 1u;
    if (mainSize <= 0.0f || spacers == 0 || m.fills > 0)
        return 0.0f;
    float used = gap * static_cast<float>(m.runs - 1);
    for (int i = 0; i < m.runs; ++i)
        used += m.main[i];
    return std::max(0.0f, mainSize - used) / static_cast<float>(spacers);
}

// Where a run sits across the stack: on a whole pixel, so a run that EndStack moves there draws
// what it draws when it is placed there.
float CrossOffset(float crossSize, float cross, LayoutAlign align)
{
    return std::round(std::max(0.0f, (crossSize - cross) * AlignShare(align)));
}

void OpenStackRun(StackEntry& entry, const StackMeasure& last, bool flex)
{
    const int index = std::min(entry.run, kStackRuns - 1);
    const float cross = last.runs > index ? last.cross[index] : 0.0f;
    const float offset = CrossOffset(entry.crossSize, cross, entry.align);
    const float along = std::round(entry.cursor);
    const ImVec2 pos = entry.horizontal ? ImVec2(entry.origin.x + along, entry.origin.y + offset)
                                        : ImVec2(entry.origin.x + offset, entry.origin.y + along);
    StackRun& run = entry.runs[index];
    run = StackRun{};
    run.placed = pos;
    run.flex = flex;
    run.span = internal::BeginDrawSpan(entry.window);
    ImGui::SetCursorScreenPos(pos);
    ImGui::BeginGroup();
    // A row that centers its runs, or puts them at its far edge, places each by its own height: the
    // text line of the run before it does not push this one's items down inside it.
    if (entry.horizontal && (entry.align == LayoutAlign::Center || entry.align == LayoutAlign::End))
        entry.window->DC.CurrLineTextBaseOffset = 0.0f;
    entry.runOpen = true;
}

void CloseStackRun(StackEntry& entry)
{
    if (!entry.runOpen)
        return;
    const int index = std::min(entry.run, kStackRuns - 1);
    // A run without items has no size. Dear ImGui would size its group up to the item before it.
    const ImVec2 placed = entry.runs[index].placed;
    const ImVec2 reach = entry.window->DC.CursorMaxPos;
    const bool empty = reach.x <= placed.x && reach.y <= placed.y;
    ImGui::EndGroup();
    entry.runOpen = false;
    const ImRect rect = empty ? ImRect(placed, placed) : GImGui->LastItemData.Rect;
    const float main = entry.horizontal ? rect.GetWidth() : rect.GetHeight();
    const float cross = entry.horizontal ? rect.GetHeight() : rect.GetWidth();
    StackMeasure& m = entry.measured;
    m.main[index] = std::max(m.main[index], main);
    m.cross[index] = std::max(m.cross[index], cross);
    m.runs = std::max(m.runs, index + 1);
    const float end = entry.horizontal ? rect.Max.x - entry.origin.x : rect.Max.y - entry.origin.y;
    entry.cursor = std::max(entry.cursor, end);
    internal::EndDrawSpan(&entry.runs[index].span);
}

// A row with fields ends where its line ends once every field has the width that the items after
// it leave. It does not in the frame those items change, or while nothing is known of them: a
// field then took room by the sizes of the frame before. That frame is not shown. The picture of
// the frame before stands in its place, moved to where the row stands now, so the change shows one
// frame later and in one step; a row without a picture that was not measured for its fields (a
// new row, or one with another number of fields than a frame ago) is not drawn until the next
// frame.
void SettleRow(StackEntry& entry, const internal::ItemRowState& row, float total)
{
    const int frame = GImGui->FrameCount;
    const ImGuiID key = ImHashStr("##facet.row", 0, entry.id);
    ImDrawList* list = entry.window->DrawList;
    if (std::fabs(entry.origin.x + total - entry.lineEnd) > 0.5f)
    {
        internal::FramePicture* picture = internal::FindFramePicture(key);
        if (internal::FramePictureUsable(picture, frame))
        {
            internal::HideDrawSpan(entry.span);
            picture->snapshot.Replay(list, list->_CmdHeader.ClipRect,
                                     ImVec2(entry.origin.x - picture->pos.x, entry.origin.y - picture->pos.y));
            picture->frame = frame;
            picture->stoodIn = frame;
        }
        else if (!(entry.known && entry.knownFills == row.fills))
        {
            internal::HideDrawSpan(entry.span);
        }
        return;
    }
    // Only a row that holds something behind a field that is no field can come out wrong: it keeps
    // its picture. A row with a child window, or one whose drawing is spread over channels, has
    // none; it shows a frame that comes out wrong as it is.
    const int fields = std::min(row.fills, internal::kItemRowFields);
    const bool follows = entry.measured.after[0] > entry.gap * static_cast<float>(fields - 1) + 0.5f;
    if (!follows || !entry.span.movable || entry.span.childrenEnd != entry.span.children)
        return;
    if (internal::FramePicture* picture = internal::TakeFramePicture(key, frame))
    {
        picture->frame = picture->snapshot.CaptureRange(list, entry.span.indexBegin) ? frame : -1;
        picture->pos = entry.origin;
    }
}

// The second step of the layout (see the top of this file): the stack's size from the sizes of this
// frame, with every run moved to where those sizes put it. Returns the size in pixels, main axis
// first.
ImVec2 SettleStack(StackEntry& entry, const internal::ItemRowState& row)
{
    StackMeasure& m = entry.measured;
    m.fills = entry.horizontal ? row.fills : 0;
    float total = entry.gap * static_cast<float>(std::max(0, m.runs - 1));
    float crossUsed = 0.0f;
    for (int i = 0; i < m.runs; ++i)
    {
        total += m.main[i];
        crossUsed = std::max(crossUsed, m.cross[i]);
        if (entry.runs[i].flex)
            m.flex |= 1u << i;
    }
    // A horizontal stack without a set height is as high as its runs; a set cross size holds
    // unless a run is larger.
    const float crossNow = entry.horizontal && entry.setCross <= 0.0f ? crossUsed : std::max(entry.crossSize, crossUsed);
    const float mainNow = std::max(entry.mainSize, total);
    const float spacer = SpacerShare(m, entry.gap, entry.mainSize);

    float along = 0.0f;
    for (int i = 0; i < m.runs; ++i)
    {
        const StackRun& run = entry.runs[i];
        if (i > 0)
            along += m.main[i - 1] + entry.gap + (run.flex ? spacer : 0.0f);
        const float start = std::round(along);
        along = start;  // the next run follows where this one stands, as when the runs were placed
        const float offset = CrossOffset(crossNow, m.cross[i], entry.align);
        const ImVec2 place = entry.horizontal ? ImVec2(entry.origin.x + start, entry.origin.y + offset)
                                              : ImVec2(entry.origin.x + offset, entry.origin.y + start);
        const ImVec2 delta(place.x - run.placed.x, place.y - run.placed.y);
        if (std::fabs(delta.x) < 0.5f && std::fabs(delta.y) < 0.5f)
            continue;
        if (run.span.movable)
            internal::MoveDrawSpan(run.span, delta);
        else if (!entry.known)
            internal::HideDrawSpan(run.span);  // nothing of the stack was shown before: unseen until it is placed
    }

    if (entry.horizontal && row.fills > 0)
    {
        // What stood after each field that was no field: the rest of the row as it was laid out,
        // less the fields behind it.
        const float laidOutEnd = entry.origin.x + entry.cursor;
        const int fields = std::min(row.fills, internal::kItemRowFields);
        float behind = 0.0f;
        for (int k = fields - 1; k >= 0; --k)
        {
            m.after[k] = std::max(0.0f, laidOutEnd - row.fieldEnd[k] - behind);
            behind += row.fieldWidth[k];
        }
        SettleRow(entry, row, total);
    }
    return ImVec2(mainNow, crossNow);
}

StackEntry* TopStack()
{
    StackStack& stack = Stacks();
    if (stack.overflow > 0 || stack.depth == 0)
        return nullptr;
    return &stack.entries[stack.depth - 1];
}

// Ends the current run and starts the next one, after a spacer (`flex`) or a break.
void NextStackRun(const char* caller, bool flex)
{
    StackEntry* entry = TopStack();
    const char* innermost = internal::InnermostScope();
    if (entry == nullptr || innermost == nullptr || std::strcmp(innermost, "BeginStack") != 0)
    {
        internal::ReportUsageError("%s outside a stack (or inside a container nested in one)", caller);
        return;
    }
    if (!entry->active || GImGui->CurrentWindow != entry->window)
        return;
    if (entry->run >= kStackRuns - 1)
        return;  // further spacers and breaks join their items to the last run
    CloseStackRun(*entry);
    const StackMeasure& last = internal::GetState<StackMeasure>(entry->id);
    entry->cursor += entry->gap + (flex ? entry->spacer : 0.0f);
    ++entry->run;
    OpenStackRun(*entry, last.scale == Scale() ? last : StackMeasure{}, flex);
}

} // namespace

void BeginStack(const char* id, const StackOptions& options)
{
    internal::PushScope("BeginStack");
    StackStack& stack = Stacks();
    if (stack.depth >= internal::kScopeStackDepth)
    {
        ++stack.overflow;
        return;
    }
    StackEntry& entry = stack.entries[stack.depth++];
    entry = StackEntry{};
    ImGuiWindow* window = internal::ControlWindow();
    if (window == nullptr)
        return;
    if (id == nullptr)
        id = "";

    ImGuiContext& g = *GImGui;
    entry.active = true;
    entry.id = window->GetID(id);
    entry.window = window;
    entry.horizontal = options.orientation == Orientation::Horizontal;
    entry.align = options.align;
    entry.gap = internal::LayoutGapPixels(options.gap);
    const internal::NextItemData next = internal::TakeNextItemData();
    const StackMeasure& last = internal::GetState<StackMeasure>(entry.id);
    entry.known = last.scale == Scale() && last.runs > 0;
    const StackMeasure known = entry.known ? last : StackMeasure{};
    entry.knownFills = known.fills;

    float width = 0.0f;
    if (!entry.horizontal || options.width != 0.0f || next.hasWidth)
        width = internal::ResolveItemWidth(options.width, next, kFill);
    const float height = options.height > 0.0f ? Px(options.height) : 0.0f;
    float widestCross = 0.0f;
    for (int i = 0; i < known.runs; ++i)
        widestCross = std::max(widestCross, known.cross[i]);
    if (entry.horizontal)
    {
        entry.mainSize = width;
        entry.setCross = height;
        entry.crossSize = height > 0.0f ? height : widestCross;
    }
    else
    {
        entry.mainSize = height;
        entry.setCross = width;
        entry.crossSize = width;
    }
    // Where the runs are placed first: by the sizes of the last frame. EndStack settles them.
    entry.spacer = SpacerShare(known, entry.gap, entry.mainSize);

    ImGui::BeginGroup();
    entry.origin = window->DC.CursorPos;
    entry.span = internal::BeginDrawSpan(window);
    entry.savedLayout = window->DC.LayoutType;
    window->DC.LayoutType = entry.horizontal ? ImGuiLayoutType_Horizontal : ImGuiLayoutType_Vertical;
    const ImVec2 spacing = g.Style.ItemSpacing;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                        entry.horizontal ? ImVec2(entry.gap, spacing.y) : ImVec2(spacing.x, entry.gap));
    const float right = entry.origin.x + (entry.horizontal ? entry.mainSize : entry.crossSize);
    if (!entry.horizontal || entry.mainSize > 0.0f)
        entry.work = internal::NarrowLayoutWorkRect(window, right);
    if (!entry.horizontal && entry.align == LayoutAlign::Stretch)
    {
        ImGui::PushItemWidth(std::max(1.0f, entry.crossSize));
        entry.pushedWidth = true;
    }
    if (entry.horizontal)
    {
        // A row of items (item.h): each item takes the width of its own content, and a width pushed
        // for the place the row stands in (the control slot of a settings row) is not for each. The
        // fields of the row, which would each fill the available width, share what its other items
        // leave of its length: the set width, else the room up to the right edge of the layout. No
        // field gets less than half the narrowest row control.
        const float line = entry.mainSize > 0.0f ? entry.mainSize : std::max(0.0f, window->WorkRect.Max.x - entry.origin.x);
        entry.lineEnd = entry.origin.x + line;
        internal::ItemRowShare share;
        share.lineEnd = entry.lineEnd;
        share.minFill = std::floor(Px(T().layout.minRowControl) * 0.5f);
        share.fields = entry.known ? known.fills : -1;
        std::memcpy(share.after, known.after, sizeof(share.after));
        entry.rowBefore = internal::BeginItemRow("BeginStack", share);
    }
    else
    {
        // A column inside a row: its fields fill its own width.
        entry.rowBefore = internal::PauseItemRow();
    }
    OpenStackRun(entry, known, false);
}

void StackSpacer()
{
    NextStackRun("StackSpacer", true);
}

void StackBreak()
{
    NextStackRun("StackBreak", false);
}

void EndStack()
{
    if (!internal::PopScope("BeginStack"))
        return;
    StackStack& stack = Stacks();
    if (stack.overflow > 0)
    {
        --stack.overflow;
        return;
    }
    if (stack.depth == 0)
        return;
    StackEntry& entry = stack.entries[--stack.depth];
    if (!entry.active)
        return;
    ImGuiWindow* window = entry.window;
    const internal::ItemRowState row = internal::RestoreItemRow(entry.rowBefore);
    if (GImGui->CurrentWindow != window)
    {
        internal::RestoreLayoutWorkRect(entry.work);
        return;  // the caller ended the window inside the stack; Dear ImGui reports that itself
    }
    CloseStackRun(entry);
    internal::EndDrawSpan(&entry.span);
    if (entry.pushedWidth)
        ImGui::PopItemWidth();
    internal::RestoreLayoutWorkRect(entry.work);
    ImGui::PopStyleVar();
    window->DC.LayoutType = entry.savedLayout;

    // The stack's own size, from this frame's sizes, with the runs moved to where they belong. The
    // group takes exactly that size: where a run was placed first does not count.
    const ImVec2 size = SettleStack(entry, row);
    const ImVec2 box = entry.horizontal ? size : ImVec2(size.y, size.x);
    ImGui::SetCursorScreenPos(entry.origin);
    ImGui::Dummy(box);
    window->DC.CursorMaxPos = ImVec2(entry.origin.x + box.x, entry.origin.y + box.y);
    ImGui::EndGroup();

    entry.measured.scale = Scale();
    internal::GetState<StackMeasure>(entry.id) = entry.measured;
}

namespace internal
{

void ClearStackStack()
{
    StackStack& stack = Stacks();
    for (int i = stack.depth - 1; i >= 0; --i)
        if (stack.entries[i].active)
        {
            RestoreLayoutWorkRect(stack.entries[i].work);
            if (stack.entries[i].window != nullptr)
                stack.entries[i].window->DC.LayoutType = stack.entries[i].savedLayout;
        }
    stack.depth = 0;
    stack.overflow = 0;
    ResetItemRows();
}

int StackFieldCount(ImGuiID id)
{
    const StackMeasure& last = GetState<StackMeasure>(id);
    return last.scale == Scale() ? last.fills : -1;
}

} // namespace internal

} // namespace facet
