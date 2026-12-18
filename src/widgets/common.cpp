// Behaviour behind widgets/common.h: the control size stack, the label column stack, the built-in strings, the edit
// session queries (fed by the item behaviour and the value drag core) and the visible row ranges
// (handed out by the list core, src/internal/list_core.h).

#include "facet/widgets/common.h"

#include <array>
#include <iterator>
#include <new>
#include <string>

#include "core/core_internal.h"
#include "facet/core/scale.h"
#include "internal/control.h"
#include "internal/list_core.h"
#include "internal/row_layout.h"
#include "internal/subsystem.h"
#include "internal/value_drag.h"

namespace facet
{
namespace
{

struct ControlSizeStack
{
    ControlSize sizes[kControlSizeStackDepth] = {};
    int depth = 0;
    int overflow = 0;  // pushes beyond the capacity, ignored but balanced by their pops
};

ControlSizeStack& SizeStack()
{
    static ControlSizeStack stack;
    return stack;
}

struct LabelColumnStack
{
    LabelColumn rules[kControlSizeStackDepth] = {};
    int depth = 0;
    int overflow = 0;  // pushes beyond the capacity, ignored but balanced by their pops
};

LabelColumnStack& ColumnStack()
{
    static LabelColumnStack stack;
    return stack;
}

// Reports sizes, rows and row groups still open at the end of the frame and clears them.
void CommonEndFrame()
{
    internal::EndFrameRows();
    ControlSizeStack& stack = SizeStack();
    const int open = stack.depth + stack.overflow;
    if (open > 0)
        internal::ReportUsageError("PushControlSize without PopControlSize: %d size(s) still pushed at EndFrame", open);
    stack.depth = 0;
    stack.overflow = 0;
    LabelColumnStack& columns = ColumnStack();
    const int rules = columns.depth + columns.overflow;
    if (rules > 0)
        internal::ReportUsageError("PushLabelColumn without PopLabelColumn: %d rule(s) still pushed at EndFrame", rules);
    columns.depth = 0;
    columns.overflow = 0;
}

void CommonShutdown()
{
    ControlSizeStack& stack = SizeStack();
    stack.depth = 0;
    stack.overflow = 0;
    ColumnStack() = LabelColumnStack{};
    internal::ClearFieldErrors();
    internal::ClearRowTrailingColumns();
}

// Every member of Strings. The static_assert below fails when a member is added to the struct
// but not to this list.
constexpr const char* Strings::*kStringMembers[] = {
    &Strings::mixed,      &Strings::loading,    &Strings::empty,     &Strings::noResults,
    &Strings::loadFailed, &Strings::select,     &Strings::confirm,   &Strings::cancel,
    &Strings::close,      &Strings::more,       &Strings::unbound,   &Strings::listening,
    &Strings::clear,      &Strings::search,     &Strings::copy,      &Strings::copied,
    &Strings::show,       &Strings::hide,       &Strings::remove,    &Strings::selectAll,
    &Strings::reset,      &Strings::back,       &Strings::next,      &Strings::previous,
    &Strings::finish,     &Strings::skip,       &Strings::browse,    &Strings::today,
    &Strings::capsLock,   &Strings::bindHold,   &Strings::bindToggle, &Strings::bindAlways,
    &Strings::bindOff,    &Strings::minimize,   &Strings::maximize,  &Strings::restore,
    &Strings::pin,        &Strings::unpin,      &Strings::apply,     &Strings::revert,
    &Strings::pageOf,     &Strings::unsavedChange, &Strings::unsavedChanges,
    &Strings::themeLight, &Strings::themeDark,  &Strings::themeSystem,
    &Strings::monthJanuary, &Strings::monthFebruary, &Strings::monthMarch, &Strings::monthApril,
    &Strings::monthMay,   &Strings::monthJune,  &Strings::monthJuly, &Strings::monthAugust,
    &Strings::monthSeptember, &Strings::monthOctober, &Strings::monthNovember, &Strings::monthDecember,
    &Strings::weekdayMonday, &Strings::weekdayTuesday, &Strings::weekdayWednesday, &Strings::weekdayThursday,
    &Strings::weekdayFriday, &Strings::weekdaySaturday, &Strings::weekdaySunday,
    &Strings::am,         &Strings::pm,         &Strings::matchCase, &Strings::wholeWord,
    &Strings::aspectLock, &Strings::swap,       &Strings::linkValues, &Strings::increase,
    &Strings::decrease,   &Strings::jumpToLatest, &Strings::invalidValue, &Strings::presets,
    &Strings::selectedCount, &Strings::add,
    &Strings::moreCount,  &Strings::collapse,   &Strings::expand,    &Strings::recent,
    &Strings::goToPage,   &Strings::holdToConfirm, &Strings::sortAscending, &Strings::sortDescending,
    &Strings::columns,    &Strings::original,   &Strings::colorRed,  &Strings::colorGreen,
    &Strings::colorBlue,  &Strings::colorAlpha, &Strings::colorHue,  &Strings::colorSaturation,
    &Strings::colorValue, &Strings::colorLightness, &Strings::colorModelRgb, &Strings::colorModelHsv,
    &Strings::colorModelHsl, &Strings::colorModelHex, &Strings::animationStatic, &Strings::animationPulse,
    &Strings::animationCycle, &Strings::animationGradient, &Strings::period, &Strings::open,
    &Strings::save,       &Strings::chooseFolder, &Strings::fileName, &Strings::fileType,
    &Strings::parentFolder, &Strings::play,     &Strings::pause,     &Strings::loopStart,
    &Strings::loopEnd,    &Strings::playhead,   &Strings::seconds,   &Strings::milliseconds,
    &Strings::framesPerSecond, &Strings::minimum, &Strings::average, &Strings::maximum,
    &Strings::newPreset,  &Strings::rename,     &Strings::duplicate, &Strings::deleteAction,
    &Strings::importAction, &Strings::exportAction, &Strings::deletePresetTitle, &Strings::deletePresetMessage,
    &Strings::modified,   &Strings::builtIn,    &Strings::action,    &Strings::primaryBind,
    &Strings::alternateBind, &Strings::conflictWith, &Strings::resetToDefault, &Strings::resultCount,
    &Strings::resultCountOne, &Strings::locked, &Strings::emptySlot, &Strings::lock,
    &Strings::unlock,     &Strings::themeDefaultAccent, &Strings::customColor, &Strings::percent,
    &Strings::zoomIn,     &Strings::zoomOut,    &Strings::stepOf,    &Strings::easeLinear,
    &Strings::ease,       &Strings::easeIn,     &Strings::easeOut,   &Strings::easeInOut,
    &Strings::colorStop,  &Strings::position,   &Strings::anchor,    &Strings::anchorTopLeft,
    &Strings::anchorTop,  &Strings::anchorTopRight, &Strings::anchorLeft, &Strings::anchorCenter,
    &Strings::anchorRight, &Strings::anchorBottomLeft, &Strings::anchorBottom, &Strings::anchorBottomRight,
    &Strings::controlPoint1, &Strings::controlPoint2,
};
constexpr size_t kStringCount = std::size(kStringMembers);
static_assert(sizeof(Strings) == kStringCount * sizeof(const char*), "kStringMembers misses a Strings member");

// The table handed out by GetStrings, pointing into owned copies.
struct StringTable
{
    Strings table;
    std::array<std::string, kStringCount> storage;
};

StringTable& Table()
{
    static StringTable strings;
    return strings;
}

} // namespace

bool NextVisibleRows(RowRange* rows)
{
    return internal::NextListRows(rows);
}

void PushControlSize(ControlSize size)
{
    ControlSizeStack& stack = SizeStack();
    if (stack.depth >= kControlSizeStackDepth)
    {
        if (stack.overflow == 0)
            internal::ReportUsageError("PushControlSize nested deeper than %d; the extra sizes are ignored",
                                       kControlSizeStackDepth);
        ++stack.overflow;
        return;
    }
    stack.sizes[stack.depth] = ResolveControlSize(size);
    ++stack.depth;
}

void PopControlSize()
{
    ControlSizeStack& stack = SizeStack();
    if (stack.overflow > 0)
    {
        --stack.overflow;
        return;
    }
    if (stack.depth == 0)
    {
        internal::ReportUsageError("PopControlSize without PushControlSize");
        return;
    }
    --stack.depth;
}

void PushLabelColumn(LabelColumn column)
{
    LabelColumnStack& stack = ColumnStack();
    if (stack.depth >= kControlSizeStackDepth)
    {
        if (stack.overflow == 0)
            internal::ReportUsageError("PushLabelColumn nested deeper than %d; the extra rules are ignored",
                                       kControlSizeStackDepth);
        ++stack.overflow;
        return;
    }
    stack.rules[stack.depth] = column;
    ++stack.depth;
}

void PopLabelColumn()
{
    LabelColumnStack& stack = ColumnStack();
    if (stack.overflow > 0)
    {
        --stack.overflow;
        return;
    }
    if (stack.depth == 0)
    {
        internal::ReportUsageError("PopLabelColumn without PushLabelColumn");
        return;
    }
    --stack.depth;
}

namespace internal
{

LabelColumn CurrentLabelColumn()
{
    const LabelColumnStack& stack = ColumnStack();
    return stack.depth > 0 ? stack.rules[stack.depth - 1] : LabelColumn::Auto;
}

} // namespace internal

ControlSize ResolveControlSize(ControlSize size)
{
    if (size != ControlSize::Inherit)
        return size;
    const ControlSizeStack& stack = SizeStack();
    return stack.depth > 0 ? stack.sizes[stack.depth - 1] : ControlSize::Regular;
}

float ControlHeight(ControlSize size)
{
    const Metrics& metrics = T().metrics;
    switch (ResolveControlSize(size))
    {
    case ControlSize::Small:
        return Px(metrics.controlHeightSmall);
    case ControlSize::Large:
        return Px(metrics.controlHeightLarge);
    default:
        return Px(metrics.controlHeight);
    }
}

TextStyle ControlTextStyle(ControlSize size)
{
    return ResolveControlSize(size) == ControlSize::Small ? TextStyle::Footnote : TextStyle::Body;
}

bool IsItemEditCommitted()
{
    // The session of the last item ended with an edit (Dear ImGui's own deactivation query, fed
    // by the item behaviour and the value drag core), and Escape did not end it.
    if (ImGui::GetCurrentContext() == nullptr)
        return false;
    return ImGui::IsItemDeactivatedAfterEdit() && !IsItemEditCanceled();
}

bool IsItemEditCanceled()
{
    if (ImGui::GetCurrentContext() == nullptr)
        return false;
    return internal::WasEditCanceled(ImGui::GetItemID());
}

void SetStrings(const Strings& strings)
{
    StringTable& current = Table();
    const Strings defaults;
    std::array<std::string, kStringCount> storage;
    try
    {
        for (size_t i = 0; i < kStringCount; ++i)
        {
            const char* text = strings.*kStringMembers[i];
            storage[i] = text != nullptr ? text : defaults.*kStringMembers[i];
        }
    }
    catch (const std::bad_alloc&)
    {
        // The old table stays in use.
        internal::LogWarning("SetStrings ran out of memory; the previous strings stay in use");
        return;
    }
    current.storage.swap(storage);
    for (size_t i = 0; i < kStringCount; ++i)
        current.table.*kStringMembers[i] = current.storage[i].c_str();
}

const Strings& GetStrings()
{
    return Table().table;
}

namespace internal
{

// Checks the control size stack at the end of every frame; Shutdown also forgets the reported
// field errors (src/internal/control.h).
Subsystem WidgetsCommonSubsystem()
{
    Subsystem subsystem;
    subsystem.name = "widgets_common";
    subsystem.shutdown = &CommonShutdown;
    subsystem.endFrame = &CommonEndFrame;
    return subsystem;
}

} // namespace internal

} // namespace facet
