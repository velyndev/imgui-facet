// Demo page: Layout. One section per widget of facet/widgets/layout.h, with its variants and
// states, and the selftest at the end of the file. The controls inside the layouts are Facet widgets
// of the other families; their labels are placeholders, not real settings.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include <facet/facet.h>

#include "page_helpers.h"
#include "pages/pages.h"
#include "widgets/layout/layout_internal.h"

namespace
{

using facet::demo::ForcedItemState;
using facet::demo::Note;
using facet::demo::Paragraph;
using facet::demo::SectionHeader;

// Capture states of the page, in the order of the FACET_DEMO_PAGE registration.
enum CaptureState
{
    kCaptureDefault = 0,
    kCaptureFocused = 1,
    kCaptureArrange = 2,
    kCaptureSplit = 3,
    kCaptureDependent = 4,
    kCaptureTiles = 5,
};

// Split views: the width slider's lowest share, the first pane's minimum and the vertical minimums
// (units), and the placeholder lines of the first pane.
constexpr int kMinSplitShare = 20;
constexpr float kSplitMin = 160.0f;
constexpr float kSplitMinVertical = 48.0f;
constexpr int kSplitLines = 8;

constexpr int kDefaultLevel = 40;
// The narrow card of the settings rows: too narrow for the label column and a control.
constexpr float kNarrowCard = 220.0f;

const char* const kSegments[] = {"First", "Second", "Third"};
const char* const kAligns[] = {"Start", "Center", "End"};
const char* const kGaps[] = {"None", "Tight", "Item", "Loose", "Section"};
// Grid column limits: index 0 is no limit, the others the column count.
const char* const kColumns[] = {"Auto", "One", "Two"};
constexpr int kGridCells = 7;
constexpr float kGridCell = 80.0f;
// The width of the stack column.
constexpr float kColumnWidth = 280.0f;
// Flow: placeholder tags of different lengths, and the line limits of the lines control.
constexpr int kFlowTags = 12;
const char* const kTags[kFlowTags] = {"Tag",          "A longer tag", "Short",       "Placeholder tag",
                                      "Another tag",  "Tag 6",        "A tag of several words", "Tag 8",
                                      "Tag nine",     "Tag 10",       "Last but one", "Last tag"};
const char* const kFlowLines[] = {"No limit", "One line", "Two lines"};
const char* const kFlowAligns[] = {"Start", "Center", "End", "Stretch"};
// Several controls in one row: the width of the key field beside its switch, in units.
constexpr float kKeyFieldWidth = 160.0f;
// List and detail: placeholder entries, and the narrow region's share of the Regular breakpoint.
constexpr int kEntries = 6;
constexpr float kNarrowShare = 0.75f;
// Item grid: the tile count, the minimum tile width (units), the tiles with a probe, and the data
// states of the state control.
constexpr int kTiles = 500;
constexpr float kTileWidth = 64.0f;
constexpr int kProbedTiles = 12;
const char* const kTileStates[] = {"Tiles", "Empty", "Loading", "Error"};

struct LayoutState
{
    // Settings rows
    bool toggle = false;
    int segment = 0;
    int level = kDefaultLevel;
    int smallPresses = 0;
    int largePresses = 0;
    float rowControlX[3] = {};      // where the controls of the first three rows start
    // Controls with their own label in front
    int frontLevel = 50;
    bool frontToggle = false;
    int frontChoice = 0;
    char frontText[64] = {};
    float largeLabelTop = 0.0f;     // the label of the Large row
    float largeTextTop = 0.0f;      // where the Large button draws its text
    bool largeStacked = false;      // the Large row is too narrow for label and control on one line
    bool narrowStacked = false;     // the rows in the narrow card stack
    // Several controls in one row
    bool glow = true;
    ImVec4 glowColor = ImVec4(0.25f, 0.55f, 1.0f, 1.0f);
    bool glowOptions = false;
    int glowStrength = 60;
    bool bindOn = false;
    facet::Keybind bind;
    ImVec4 outlineColor = ImVec4(1.0f, 0.75f, 0.2f, 1.0f);
    bool outlineOptions = false;
    int outlineWidth = 2;
    facet::Keybind endBind;
    ImVec4 endColor = ImVec4(0.3f, 0.8f, 0.55f, 1.0f);
    bool endOn = true;
    bool qualityOn = true;
    int quality = 1;
    bool qualityOptions = false;
    bool volumeOn = true;
    int volume = 70;
    bool limitOn = false;
    int limit = 60;
    int rangeFrom = 0;
    int rangeTo = 2;
    int limitUnit = 0;
    int morePresses = 0;
    // Stack
    int stackPresses[3] = {};
    float applyRight = 0.0f;
    float actionsRight = 0.0f;
    int stackAlign = 1;
    float sizeCenters[3] = {};
    int stackGap = 2;
    float columnTops[2] = {};       // bottom of the first and top of the second item of the column
    int otherPresses = 0;           // the buttons of the size row and the column
    int centeredLabel = 0;          // which label the first button of the centered row shows
    float centeredGaps[2] = {};     // the room left and right of the centered buttons
    // Grid
    int gridColumns = 0;
    float gridCellX[kGridCells] = {};
    // Flow
    int flowLines = 0;
    int flowAlign = 0;
    int flowWidth = 100;
    int flowShown = 0;
    bool tags[kFlowTags] = {};
    // Split view
    int splitWidth = 100;
    float splitRatio = 0.4f;
    float splitVertical = 0.5f;
    int splitPresses = 0;
    float endRatio = 0.0f;          // the ratio End gave, for the selftest
    // Dependent group
    bool parentEnabled = false;
    bool childToggle = false;
    int childLevel = 50;
    bool hideParent = false;
    bool hiddenToggle = false;
    // List and detail
    bool listDetailNarrow = false;
    bool detailOpen = false;
    int entry = 0;
    int detailPresses = 0;
    // Panels
    float panelSizes[3] = {0.25f, 0.5f, 0.25f};
    bool panelOpen[3] = {};
    int panelPresses = 0;
    // Item grid
    int tileState = 0;
    ImGuiSelectionBasicStorage tileSelection;
    int activatedTile = -1;
    bool gridOpen = false;
};

// Height of the sample regions: a few large control heights in design units, so it follows the
// tokens.
constexpr float kRegionControls = 5.0f;

float RegionHeight()
{
    return facet::T().metrics.controlHeightLarge * kRegionControls;
}

LayoutState& State()
{
    static LayoutState state;
    return state;
}

bool Focused(const facet::demo::PageCtx& ctx)
{
    return ctx.capture && ctx.captureState == kCaptureFocused;
}

// Records the reset button of the settings row `label` that just ended as a probe.
void ProbeReset(facet::demo::PageCtx& ctx, const char* name, const char* label)
{
    const facet::internal::RowLayout& row = facet::internal::LastSettingsRowLayout();
    const float gap = facet::Px(facet::T().spacing.sm);
    const float side = row.control.GetHeight();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImGuiID id = ImHashStr("##reset", 0, window->GetID(label));
    const ImVec2 min(row.control.Max.x + gap, row.control.Min.y);
    facet::demo::ProbeRect(ctx, name, id, min, ImVec2(min.x + side, min.y + side));
}

void SettingsRows(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Settings row");
    Paragraph("A label column and a control column. The controls of a column of rows start at one x "
              "whatever the label lengths; a label too long for its column ends in an ellipsis and "
              "shows in full on hover. The labels are placeholders.");
    facet::BeginSettingsRow("Switch", {.description = "A description line under the label."});
    if (Focused(ctx))
        ctx.ForceNextItemState(ForcedItemState::Focused);
    facet::Toggle("##value", &s.toggle);
    ctx.Probe("layout.row.toggle");
    s.rowControlX[0] = ImGui::GetItemRectMin().x;
    facet::EndSettingsRow();

    facet::BeginSettingsRow("A placeholder label long enough to end in an ellipsis");
    facet::SegmentedControl("##value", &s.segment, kSegments);
    ctx.Probe("layout.row.segment");
    s.rowControlX[1] = ImGui::GetItemRectMin().x;
    facet::EndSettingsRow();

    facet::BeginSettingsRow("Level", {.icon = facet::Icon("sliders"), .modified = s.level != kDefaultLevel,
                                      .resetButton = true});
    facet::Slider("##value", &s.level, 0, 100);
    ctx.Probe("layout.row.slider");
    s.rowControlX[2] = ImGui::GetItemRectMin().x;
    facet::EndSettingsRow();
    ProbeReset(ctx, "layout.row.reset", "Level");
    if (facet::SettingsRowResetPressed())
        s.level = kDefaultLevel;
    Note("Switch %s, segment %d, level %d (the reset button shows while the level differs from %d).",
         s.toggle ? "on" : "off", s.segment + 1, s.level, kDefaultLevel);

    // Control sizes: the label sits on the line of the control's text.
    facet::PushControlSize(facet::ControlSize::Small);
    facet::BeginSettingsRow("Small control");
    if (facet::Button("Count a press"))
        ++s.smallPresses;
    ctx.Probe("layout.row.small");
    facet::EndSettingsRow();
    facet::PopControlSize();
    facet::BeginSettingsRow("Large control");
    if (facet::Button("Count a press", {.size = facet::ControlSize::Large}))
        ++s.largePresses;
    ctx.Probe("layout.row.large");
    {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        facet::PushTextStyle(facet::ControlTextStyle(facet::ControlSize::Large));
        s.largeTextTop = facet::CenteredTextY(min.y, max.y - min.y);
        facet::PopTextStyle();
    }
    facet::EndSettingsRow();
    s.largeLabelTop = facet::internal::LastSettingsRowLayout().label.Min.y;
    s.largeStacked = facet::internal::LastSettingsRowLayout().stacked;
    Note("Presses: small %d, large %d.", s.smallPresses, s.largePresses);

    // A narrow region: the control goes under its label.
    ImGui::Spacing();
    facet::BeginCard("Narrow region", {.width = facet::demo::DemoWidth(kNarrowCard)});
    facet::BeginSettingsRow("Switch##narrow", {.description = "The control sits under the label here."});
    facet::Toggle("##value", &s.toggle);
    ctx.Probe("layout.row.narrow");
    facet::EndSettingsRow();
    s.narrowStacked = facet::internal::LastSettingsRowLayout().stacked;
    facet::EndCard();

    ImGui::Spacing();
    ImGui::BeginDisabled();
    facet::BeginSettingsRow("Disabled row", {.description = "Label and description follow the disabled control."});
    bool off = false;
    facet::Toggle("##value", &off);
    facet::EndSettingsRow();
    ImGui::EndDisabled();

    // Several controls in one row: a horizontal stack in the control slot.
    ImGui::Spacing();
    Paragraph("A row holds several controls when a horizontal stack sits in its control slot: a switch with its "
              "color and a button for more options, a switch with its key, a color with its options. The names "
              "and values are placeholders.");
    const facet::StackOptions side{.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center};
    facet::BeginSettingsRow("Glow", {.description = "On or off, its color, and more in a popover."});
    facet::BeginStack("##controls", side);
    facet::Toggle("##on", &s.glow);
    ctx.Probe("layout.multi.toggle");
    facet::ColorWell("##color", &s.glowColor, {.alpha = true});
    ctx.Probe("layout.multi.color");
    if (facet::IconButton("More options", facet::Icon("settings")))
        s.glowOptions = !s.glowOptions;
    ctx.Probe("layout.multi.more");
    if (facet::BeginPopover("options", &s.glowOptions, {.width = 240.0f}))
    {
        facet::Slider("Strength", &s.glowStrength, 0, 100, {.format = "%d %%"});
        ctx.Probe("layout.multi.strength");
        facet::EndPopover();
    }
    facet::EndStack();
    facet::EndSettingsRow();

    facet::BeginSettingsRow("Placeholder action");
    facet::BeginStack("##controls", side);
    facet::Toggle("##on", &s.bindOn);
    facet::KeybindCapture("##key", &s.bind, {.width = kKeyFieldWidth});
    ctx.Probe("layout.multi.key");
    facet::EndStack();
    facet::EndSettingsRow();

    facet::BeginSettingsRow("Outline");
    facet::BeginStack("##controls", side);
    facet::ColorWell("##color", &s.outlineColor);
    if (facet::IconButton("Outline options", facet::Icon("settings")))
        s.outlineOptions = !s.outlineOptions;
    if (facet::BeginPopover("options", &s.outlineOptions, {.width = 240.0f}))
    {
        facet::Slider("Width", &s.outlineWidth, 1, 8);
        facet::EndPopover();
    }
    facet::EndStack();
    facet::EndSettingsRow();

    // The same controls at the end of the row: controlAlign makes the control column the stack.
    facet::BeginSettingsRow("At the end of the row", {.description = "A key, a color, options and the switch.",
                                                      .controlAlign = facet::Align::End});
    facet::KeybindCapture("##key", &s.endBind, {.compact = true});
    facet::ColorWell("##color", &s.endColor);
    if (facet::IconButton("Options", facet::Icon("settings")))
        ++s.morePresses;
    facet::Toggle("##on", &s.endOn);
    ctx.Probe("layout.multi.end");
    facet::EndSettingsRow();
    Note("Glow %s at %d %%, the action %s.", s.glow ? "on" : "off", s.glowStrength, s.bindOn ? "on" : "off");

    // Fields in such a row: they share what the other controls leave of it.
    ImGui::Spacing();
    Paragraph("A field in such a row (a dropdown, a slider, a number) takes the room the other controls leave, "
              "so a button after it stays in the row; two fields share that room, and a field with a width of "
              "its own keeps it.");
    facet::BeginSettingsRow("Quality");
    facet::BeginStack("##controls", side);
    facet::Toggle("##on", &s.qualityOn);
    facet::Dropdown("##value", &s.quality, kSegments);
    ctx.Probe("layout.multi.dropdown");
    if (facet::IconButton("Quality options", facet::Icon("settings")))
        ++s.morePresses;
    ctx.Probe("layout.multi.after");
    facet::EndStack();
    facet::EndSettingsRow();

    facet::BeginSettingsRow("Volume");
    facet::BeginStack("##controls", side);
    facet::Toggle("##on", &s.volumeOn);
    facet::Slider("##value", &s.volume, 0, 100, {.format = "%d %%"});
    if (facet::IconButton("Volume options", facet::Icon("settings")))
        ++s.morePresses;
    facet::EndStack();
    facet::EndSettingsRow();

    facet::BeginSettingsRow("From and to");
    facet::BeginStack("##controls", side);
    facet::Dropdown("##from", &s.rangeFrom, kSegments);
    facet::Dropdown("##to", &s.rangeTo, kSegments);
    facet::EndStack();
    facet::EndSettingsRow();

    facet::BeginSettingsRow("Limit");
    facet::BeginStack("##controls", side);
    facet::Checkbox("##on", &s.limitOn);
    facet::NumberInput("##value", &s.limit, {.width = kKeyFieldWidth});
    facet::SegmentedControl("##unit", &s.limitUnit, kSegments);
    facet::EndStack();
    facet::EndSettingsRow();
    Note("Quality %s, volume %d %%, options pressed %d time(s).", kSegments[s.quality], s.volume, s.morePresses);

    // Controls with a label of their own in front take the same column.
    ImGui::Spacing();
    Paragraph("Controls with a label of their own in front take the same label column, so they line up with "
              "the rows above whatever their labels say; a slider's value column is shared, so the tracks keep "
              "one length. Below the label column and the narrowest control the label keeps only its text. The "
              "labels are placeholders.");
    facet::Slider("Volume", &s.frontLevel, 0, 100, {.format = "%d %%"});
    ctx.Probe("layout.front.slider");
    facet::Toggle("Placeholder switch", &s.frontToggle, {.width = facet::kFill});
    ctx.Probe("layout.front.toggle");
    facet::Dropdown("Quality", &s.frontChoice, kSegments);
    ctx.Probe("layout.front.dropdown");
    facet::TextField("A placeholder label longer than the label column", s.frontText, sizeof(s.frontText),
                     {.placeholder = "Placeholder text"});
    ctx.Probe("layout.front.field");
    Note("Volume %d, switch %s, quality %s.", s.frontLevel, s.frontToggle ? "on" : "off", kSegments[s.frontChoice]);
}

void Stacks(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Stack");
    Paragraph("Items in a row or a column with a gap token. In the first row a spacer takes the free "
              "space, so the last button sits at the end. The second row stands between two spacers: "
              "its first button changes its label on every press, and the row is centered again in "
              "that same frame. The third row centers controls of three sizes on one line, with a "
              "break between them.");
    facet::BeginStack("actions", {.orientation = facet::Orientation::Horizontal, .width = facet::kFill});
    if (facet::Button("Back"))
        ++s.stackPresses[0];
    ctx.Probe("layout.stack.back");
    if (facet::Button("Next"))
        ++s.stackPresses[1];
    ctx.Probe("layout.stack.next");
    facet::StackSpacer();
    if (facet::Button("Apply", {.variant = facet::ButtonVariant::Primary}))
        ++s.stackPresses[2];
    ctx.Probe("layout.stack.apply");
    s.applyRight = ImGui::GetItemRectMax().x;
    facet::EndStack();
    ctx.Probe("layout.stack.actions");
    s.actionsRight = ImGui::GetItemRectMax().x;
    Note("Presses: back %d, next %d, apply %d.", s.stackPresses[0], s.stackPresses[1], s.stackPresses[2]);

    static const char* const kCenteredLabels[] = {"Change this label###change", "Short###change",
                                                  "A label that is a good deal longer###change"};
    facet::BeginStack("centered", {.orientation = facet::Orientation::Horizontal, .width = facet::kFill});
    facet::StackSpacer();
    if (facet::Button(kCenteredLabels[s.centeredLabel % 3]))
        ++s.centeredLabel;
    ctx.Probe("layout.stack.change");
    const float centeredLeft = ImGui::GetItemRectMin().x;
    if (facet::Button("Beside it"))
        ++s.otherPresses;
    const float centeredRight = ImGui::GetItemRectMax().x;
    facet::StackSpacer();
    facet::EndStack();
    s.centeredGaps[0] = centeredLeft - ImGui::GetItemRectMin().x;
    s.centeredGaps[1] = ImGui::GetItemRectMax().x - centeredRight;

    const facet::LayoutAlign aligns[] = {facet::LayoutAlign::Start, facet::LayoutAlign::Center, facet::LayoutAlign::End};
    facet::BeginSettingsRow("Alignment");
    facet::SegmentedControl("##value", &s.stackAlign, kAligns);
    ctx.Probe("layout.stack.align");
    facet::EndSettingsRow();
    facet::BeginStack("sizes", {.orientation = facet::Orientation::Horizontal, .align = aligns[s.stackAlign]});
    if (facet::Button("Small", {.size = facet::ControlSize::Small}))
        ++s.otherPresses;
    s.sizeCenters[0] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    facet::StackBreak();
    if (facet::Button("Regular"))
        ++s.otherPresses;
    s.sizeCenters[1] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    facet::StackBreak();
    if (facet::Button("Large", {.size = facet::ControlSize::Large}))
        ++s.otherPresses;
    s.sizeCenters[2] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    facet::EndStack();

    facet::BeginSettingsRow("Gap");
    facet::SegmentedControl("##value", &s.stackGap, kGaps);
    ctx.Probe("layout.stack.gap");
    facet::EndSettingsRow();
    const facet::Gap gaps[] = {facet::Gap::None, facet::Gap::Tight, facet::Gap::Item, facet::Gap::Loose, facet::Gap::Section};
    facet::BeginStack("column", {.gap = gaps[s.stackGap], .align = facet::LayoutAlign::Stretch,
                                 .width = facet::demo::DemoWidth(kColumnWidth)});
    if (facet::Button("First in the column"))
        ++s.otherPresses;
    s.columnTops[0] = ImGui::GetItemRectMax().y;
    if (facet::Button("Second in the column"))
        ++s.otherPresses;
    s.columnTops[1] = ImGui::GetItemRectMin().y;
    facet::EndStack();
    Note("Presses of the buttons in the size row and the column: %d.", s.otherPresses);
}

void Grids(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Grid");
    Paragraph("Equal columns that reflow with the width: as many columns of the minimum cell width "
              "as fit. The last cell spans two columns. The cells are placeholders.");
    facet::BeginSettingsRow("Columns");
    facet::SegmentedControl("##value", &s.gridColumns, kColumns);
    ctx.Probe("layout.grid.columns");
    facet::EndSettingsRow();
    facet::BeginGrid("cells", {.minCellWidth = kGridCell, .maxColumns = s.gridColumns});
    for (int i = 0; i < kGridCells; ++i)
    {
        facet::GridNext({.columnSpan = i == kGridCells - 1 ? 2 : 1});
        ImGui::PushID(i);
        facet::BeginCard("##cell");
        Note("Cell %d", i + 1);
        facet::EndCard();
        ImGui::PopID();
        s.gridCellX[i] = ImGui::GetItemRectMin().x;
    }
    facet::EndGrid();
}

void Separators()
{
    SectionHeader("Separator");
    Paragraph("Hairlines snapped to whole pixels: across the width, between items on one line, and "
              "with a section text at the start or in the middle.");
    facet::SeparatorText("Section text");
    Note("Content of a section.");
    facet::Separator();
    facet::Badge("Item 1");
    ImGui::SameLine();
    facet::Separator({.orientation = facet::Orientation::Vertical});
    ImGui::SameLine();
    facet::Badge("Item 2");
    ImGui::SameLine();
    facet::Separator({.orientation = facet::Orientation::Vertical, .opaque = true});
    ImGui::SameLine();
    facet::Badge("Item 3");
    facet::SeparatorText("Centered section text", {.centered = true});
    facet::Separator({.opaque = true});
}

void Flows(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Flow");
    Paragraph("Items of different widths that wrap onto new lines, such as chips and tags. With a line "
              "limit, the items that do not fit are counted in a chip at the end. The tags are "
              "placeholders; a click or Space selects one.");
    facet::BeginSettingsRow("Lines");
    facet::SegmentedControl("##value", &s.flowLines, kFlowLines);
    ctx.Probe("layout.flow.lines");
    facet::EndSettingsRow();
    facet::BeginSettingsRow("Alignment##flow");
    facet::SegmentedControl("##value", &s.flowAlign, kFlowAligns);
    facet::EndSettingsRow();
    facet::BeginSettingsRow("Width##flow");
    facet::Slider("##value", &s.flowWidth, kMinSplitShare, 100, {.format = "%d %%"});
    facet::EndSettingsRow();
    const facet::LayoutAlign aligns[] = {facet::LayoutAlign::Start, facet::LayoutAlign::Center, facet::LayoutAlign::End,
                                         facet::LayoutAlign::Stretch};
    const float width = std::max(1.0f, facet::AvailableWidthUnits() * static_cast<float>(s.flowWidth) / 100.0f);
    facet::BeginFlow("tags", {.align = aligns[s.flowAlign], .maxLines = s.flowLines, .width = width});
    s.flowShown = 0;
    for (int i = 0; i < kFlowTags; ++i)
    {
        if (!facet::FlowNext())
            continue;
        ++s.flowShown;
        ImGui::PushID(i);
        if (facet::Chip(kTags[i], {.selected = s.tags[i]}))
            s.tags[i] = !s.tags[i];
        ImGui::PopID();
        char probe[32];
        std::snprintf(probe, sizeof(probe), "layout.flow.%d", i);
        ctx.Probe(probe);
    }
    facet::EndFlow();
    int selected = 0;
    for (const bool tag : s.tags)
        selected += tag ? 1 : 0;
    Note("%d of %d tags shown, %d selected.", s.flowShown, kFlowTags, selected);
}

// Records the divider of the split view that just ended as a probe.
void ProbeDivider(facet::demo::PageCtx& ctx, const char* name)
{
    const facet::internal::LayoutDividerRecord& divider = facet::internal::LastSplitViewDivider();
    facet::demo::ProbeRect(ctx, name, divider.id, divider.band.Min, divider.band.Max);
}

void SplitViews(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Split view");
    Paragraph("Two panes with a divider. Drag the divider or focus it with Tab and use the arrow keys, "
              "Home and End; a double click goes back to the first ratio. The first view is "
              "collapsible: dragging past half a minimum, or Enter, collapses its first pane. Narrow the "
              "width to see the minimums hold and, in a Compact width, the panes stack. The pane texts "
              "are placeholders.");
    facet::BeginSettingsRow("Width");
    facet::Slider("##value", &s.splitWidth, kMinSplitShare, 100, {.format = "%d %%"});
    ctx.Probe("layout.split.width");
    facet::EndSettingsRow();
    const float share = static_cast<float>(s.splitWidth) / 100.0f;
    const float width = std::max(1.0f, facet::AvailableWidthUnits() * share);
    if (ctx.capture && ctx.captureState == kCaptureSplit)
        ctx.ForceNextItemState(ForcedItemState::Focused, 0);
    // Stacked in a Compact width, the panes need the height of both minimums.
    const float height = RegionHeight() * (facet::WidthClassOf(width) == facet::WidthClass::Compact ? 2.0f : 1.0f);
    facet::BeginSplitView("split", &s.splitRatio,
                          {.minFirst = kSplitMin, .collapsible = true, .width = width, .height = height});
    if (facet::Button("Count a press", {.width = facet::kFill}))
        ++s.splitPresses;
    ctx.Probe("layout.split.first");
    for (int line = 0; line < kSplitLines; ++line)
        Note("Placeholder line %d of the first pane.", line + 1);
    facet::SplitViewNext();
    Note("Second pane. Ratio %.2f, button presses %d.", s.splitRatio, s.splitPresses);
    if (facet::Button("Count a press##second"))
        ++s.splitPresses;
    ctx.Probe("layout.split.second");
    facet::EndSplitView();
    ProbeDivider(ctx, "layout.split.divider");
    if (ctx.capture && ctx.captureState == kCaptureSplit)
        ctx.RevealInCapture();

    ImGui::Spacing();
    facet::BeginSplitView("vertical", &s.splitVertical,
                          {.orientation = facet::Orientation::Vertical, .minFirst = kSplitMinVertical,
                           .minSecond = kSplitMinVertical, .width = width, .height = RegionHeight()});
    Note("Top pane of a vertical split.");
    facet::SplitViewNext();
    Note("Bottom pane. Ratio %.2f.", s.splitVertical);
    facet::EndSplitView();
    ProbeDivider(ctx, "layout.split.vertical");
}

void ListDetails(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("List and detail");
    Paragraph("A list beside its detail. In a Compact width only one shows: choosing an entry opens the "
              "detail, and its back button returns to the list. Narrow the width to see it. The entries "
              "are placeholders.");
    facet::BeginSettingsRow("Narrow region");
    facet::Toggle("##value", &s.listDetailNarrow);
    ctx.Probe("layout.ld.narrow");
    facet::EndSettingsRow();
    // Narrow: three quarters of the Regular breakpoint, a Compact width at every scale.
    const float available = facet::AvailableWidthUnits();
    const float width = s.listDetailNarrow ? std::min(available, facet::T().layout.regularFrom * kNarrowShare) : available;
    facet::BeginCard("##listdetail", {.width = width});
    facet::BeginListDetail("listdetail", &s.detailOpen, {.height = RegionHeight()});
    if (facet::BeginListPane())
    {
        for (int i = 0; i < kEntries; ++i)
        {
            char label[32];
            std::snprintf(label, sizeof(label), "Entry %d", i + 1);
            if (facet::Button(label, {.variant = facet::ButtonVariant::Plain, .width = facet::kFill}))
            {
                s.entry = i;
                s.detailOpen = true;
            }
            char probe[32];
            std::snprintf(probe, sizeof(probe), "layout.ld.entry.%d", i);
            ctx.Probe(probe);
        }
        facet::EndListPane();
    }
    if (facet::BeginDetailPane())
    {
        ctx.Probe("layout.ld.back");  // the back button in a Compact width
        Note("Detail of entry %d. Placeholder text of the detail pane.", s.entry + 1);
        if (facet::Button("Count a press##detail"))
            ++s.detailPresses;
        ctx.Probe("layout.ld.detail");
        Note("Presses: %d.", s.detailPresses);
        facet::EndDetailPane();
    }
    facet::EndListDetail();
    facet::EndCard();
}

void PanelsSection(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Panels");
    Paragraph("Resizable panels with headers. A divider moves room between its two neighbours only; the "
              "header of a collapsible panel folds it to a strip, and the strip's button brings it back. "
              "The middle panel cannot collapse. The texts are placeholders.");
    // Stacked in a Compact width, the panels need more height.
    const float height = RegionHeight() * (facet::AvailableWidthClass() == facet::WidthClass::Compact ? 2.0f : 1.0f);
    facet::BeginPanels("panels", s.panelSizes, {.height = height});
    const char* const titles[] = {"First panel", "Middle panel", "Last panel"};
    const char* const probes[] = {"layout.panels.0", "layout.panels.1", "layout.panels.2"};
    const facet::Icon icons[] = {facet::Icon("layers"), facet::Icon(), facet::Icon("sliders")};
    for (int i = 0; i < 3; ++i)
    {
        const bool open = facet::BeginPanel(titles[i], {.icon = icons[i], .collapsible = i != 1});
        // The header, or the strip's button while collapsed: the last item after BeginPanel. It is
        // recorded once the panel's content (a child window) has ended, in the window it belongs to.
        const ImGuiID headerId = ImGui::GetItemID();
        const ImVec2 headerMin = ImGui::GetItemRectMin();
        const ImVec2 headerMax = ImGui::GetItemRectMax();
        s.panelOpen[i] = open;
        if (!open)
        {
            facet::demo::ProbeRect(ctx, probes[i], headerId, headerMin, headerMax);
            continue;
        }
        Note("Placeholder content of the %s.", i == 0 ? "first panel" : (i == 1 ? "middle panel" : "last panel"));
        if (i == 1)
        {
            if (facet::Button("Count a press##panel"))
                ++s.panelPresses;
            ctx.Probe("layout.panels.button");
            Note("Presses: %d.", s.panelPresses);
        }
        facet::EndPanel();
        facet::demo::ProbeRect(ctx, probes[i], headerId, headerMin, headerMax);
    }
    facet::EndPanels();
    const facet::internal::LayoutDividerRecord divider = facet::internal::LastPanelsDivider(1);
    if (divider.id != 0)
        facet::demo::ProbeRect(ctx, "layout.panels.divider", divider.id, divider.band.Min, divider.band.Max);
    Note("Sizes %.2f, %.2f, %.2f.", s.panelSizes[0], s.panelSizes[1], s.panelSizes[2]);
}

void Dependent(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Dependent group");
    Paragraph("Settings that only apply while the setting above them is on. Off, the first group stays "
              "visible and disabled, and Tab skips it; the second group collapses. The labels are "
              "placeholders.");
    facet::BeginSettingsRow("Parent setting");
    facet::Toggle("##value", &s.parentEnabled);
    ctx.Probe("layout.dep.parent");
    facet::EndSettingsRow();
    if (facet::BeginDependentGroup("disable", s.parentEnabled))
    {
        facet::BeginSettingsRow("Child switch");
        facet::Toggle("##value", &s.childToggle);
        ctx.Probe("layout.dep.child");
        facet::EndSettingsRow();
        facet::BeginSettingsRow("Child level");
        facet::Slider("##value", &s.childLevel, 0, 100);
        facet::EndSettingsRow();
        facet::EndDependentGroup();
    }
    facet::BeginSettingsRow("Second parent");
    facet::Toggle("##value", &s.hideParent);
    ctx.Probe("layout.dep.hideparent");
    facet::EndSettingsRow();
    if (facet::BeginDependentGroup("hide", s.hideParent, {.mode = facet::DependentMode::Hide}))
    {
        facet::BeginSettingsRow("Shown while on");
        facet::Toggle("##value", &s.hiddenToggle);
        ctx.Probe("layout.dep.hidden");
        facet::EndSettingsRow();
        facet::EndDependentGroup();
    }
    if (ctx.capture && ctx.captureState == kCaptureDependent)
        ctx.RevealInCapture();
    Note("Child switch %s, level %d; the second group's switch %s.", s.childToggle ? "on" : "off", s.childLevel,
         s.hiddenToggle ? "on" : "off");
}

void Tiles(facet::demo::PageCtx& ctx, LayoutState& s)
{
    SectionHeader("Item grid");
    Paragraph("A scrolling grid of equal tiles that reflows with the width and submits only the visible "
              "tiles. Click, Ctrl, Shift, a drag from between the tiles and the arrow keys select; a "
              "double click or Enter activates a tile. The tiles are numbered placeholders.");
    facet::BeginSettingsRow("Data state");
    facet::SegmentedControl("##value", &s.tileState, kTileStates);
    ctx.Probe("layout.tiles.state");
    facet::EndSettingsRow();
    const facet::DataState states[] = {facet::DataState::Ready, facet::DataState::Ready, facet::DataState::Loading,
                                       facet::DataState::Error};
    const int count = s.tileState == 1 ? 0 : kTiles;
    if (facet::Button("Clear the selection"))
        s.tileSelection.Clear();
    ctx.Probe("layout.tiles.before");
    if (ctx.capture && ctx.captureState == kCaptureTiles)
    {
        s.tileSelection.Clear();
        s.tileSelection.SetItemSelected(1, true);
        s.tileSelection.SetItemSelected(2, true);
        ctx.ForceNextItemState(ForcedItemState::Focused, 2);
    }
    s.gridOpen = facet::BeginItemGrid("tiles", count, &s.tileSelection,
                                      {.minTileWidth = kTileWidth, .state = states[s.tileState], .height = RegionHeight()});
    if (s.gridOpen)
    {
        facet::RowRange tiles;
        while (facet::NextVisibleRows(&tiles))
            for (int i = tiles.first; i < tiles.last; ++i)
            {
                if (facet::ItemGridTile(i))
                    s.activatedTile = i;
                const ImVec2 min = ImGui::GetItemRectMin();
                const ImVec2 max = ImGui::GetItemRectMax();
                if (i < kProbedTiles)
                {
                    char probe[32];
                    std::snprintf(probe, sizeof(probe), "layout.tiles.%d", i);
                    ctx.Probe(probe);
                }
                // The tile's content: a hairline frame, so a tile at rest reads as one, and its
                // number, centered, in the label color.
                facet::StrokeRect(ImGui::GetWindowDrawList(), min, max, facet::ToU32(facet::T().colors.separator),
                                  facet::Px(facet::T().radii.control), facet::HairlineThickness());
                char number[16];
                std::snprintf(number, sizeof(number), "%d", i + 1);
                facet::PushTextStyle(facet::TextStyle::Body);
                const ImVec2 size = ImGui::CalcTextSize(number);
                ImGui::GetWindowDrawList()->AddText(ImVec2(std::floor((min.x + max.x - size.x) * 0.5f),
                                                           facet::CenteredTextY(min.y, max.y - min.y)),
                                                    facet::ToU32(facet::T().colors.label), number);
                facet::PopTextStyle();
            }
        facet::EndItemGrid();
    }
    ctx.Probe("layout.tiles.grid");
    if (ctx.capture && ctx.captureState == kCaptureTiles)
        ctx.RevealInCapture();
    if (facet::Button("Select every tile"))
        for (int i = 0; i < count; ++i)
            s.tileSelection.SetItemSelected(static_cast<ImGuiID>(i), true);
    ctx.Probe("layout.tiles.after");
    Note("%d tiles selected; last activated: %d.", s.tileSelection.Size, s.activatedTile >= 0 ? s.activatedTile + 1 : 0);
}

} // namespace

FACET_DEMO_PAGE("layout", "Layout", "Widgets", 90, "default", "focused", "arrange", "split", "dependent", "tiles")
{
    facet::demo::PageHeader("Layout",
                            "Stacks, grids, flow layout, split views, panels, list and detail, settings rows, "
                            "dependent groups, separators and item grids.");
    facet::demo::ReadyFamilyNote("layout");
    LayoutState& s = State();
    if (ctx.capture)
        s.parentEnabled = s.hideParent = ctx.captureState == kCaptureDependent;
    SettingsRows(ctx, s);
    Dependent(ctx, s);
    Stacks(ctx, s);
    Grids(ctx, s);
    if (ctx.capture && ctx.captureState == kCaptureArrange)
        ctx.RevealInCapture();
    Separators();
    Flows(ctx, s);
    SplitViews(ctx, s);
    ListDetails(ctx, s);
    PanelsSection(ctx, s);
    Tiles(ctx, s);
}

FACET_DEMO_SELFTEST("layout")
{
    using T = facet::demo::Target;
    test.Do([] {
        LayoutState& s = State();
        s.toggle = false;
        s.segment = 0;
        s.level = kDefaultLevel;
        s.smallPresses = 0;
        s.largePresses = 0;
        s.frontLevel = 50;
        s.frontToggle = false;
        s.frontChoice = 0;
        s.frontText[0] = '\0';
        for (int& presses : s.stackPresses)
            presses = 0;
        s.otherPresses = 0;
        s.centeredLabel = 0;
        s.stackAlign = 1;
        s.stackGap = 2;
        s.gridColumns = 0;
        s.hiddenToggle = false;
        s.childLevel = 50;
        s.splitVertical = 0.5f;
        s.flowLines = 0;
        s.flowAlign = 0;
        s.flowWidth = 100;
        for (bool& tag : s.tags)
            tag = false;
    });

    // Settings rows: one column, the label on the control's text line, stacked when narrow.
    test.Expect("the controls of a column of settings rows start at one x", [] {
        const LayoutState& s = State();
        return std::fabs(s.rowControlX[0] - s.rowControlX[1]) < 0.5f && std::fabs(s.rowControlX[0] - s.rowControlX[2]) < 0.5f;
    });
    test.Expect("the label of the Large row sits on the button's text line (or above it when stacked)", [] {
        const LayoutState& s = State();
        return s.largeStacked ? s.largeLabelTop < s.largeTextTop : std::fabs(s.largeLabelTop - s.largeTextTop) < 0.5f;
    });
    test.Expect("the rows of the narrow card stack their control", [] { return State().narrowStacked; });
    // Several controls in one row: each takes its own clicks, and the options button opens its popover.
    test.Do([] {
        LayoutState& s = State();
        s.glow = true;
        s.glowOptions = false;
    });
    test.Reveal("layout.multi.toggle");
    test.Click("layout.multi.toggle");
    test.Expect("the switch of a row with several controls flips", [] { return !State().glow; });
    test.Click("layout.multi.more");
    test.Expect("the options button beside it opens its popover", [] { return State().glowOptions; });
    test.ExpectVisible("layout.multi.strength");
    test.KeyPress(ImGuiKey_Escape);
    test.Expect("Escape closes the popover", [] { return !State().glowOptions; });
    test.Click("layout.multi.toggle");
    test.Expect("and the switch still takes its click", [] { return State().glow; });
    // Controls with their own label: a click just past the label column lands on each control, the
    // start of the slider's track included, whatever the label says.
    {
        const float past = facet::T().layout.labelColumn + facet::T().spacing.xs;
        const auto AtColumn = [past](const char* probe) { return T::Item(probe, 0.0f, 0.5f).Offset(past, 0.0f); };
        test.MouseMove(AtColumn("layout.front.slider"));
        test.MouseDown();
        test.MouseUp();
        test.Expect("a click past the label column lands at the start of the slider's track",
                    [] { return State().frontLevel < 25; });
        test.MouseMove(AtColumn("layout.front.toggle"));
        test.MouseDown();
        test.MouseUp();
        test.Expect("a click past the label column flips the switch", [] { return State().frontToggle; });
        test.MouseMove(AtColumn("layout.front.field"));
        test.MouseDown();
        test.MouseUp();
        test.ExpectFocused("layout.front.field");
        test.Type("typed");
        test.Expect("the field with a cut label takes the typed text",
                    [] { return std::string(State().frontText) == "typed"; });
        test.KeyPress(ImGuiKey_Escape);
    }
    // Mouse and keyboard reach the controls in the rows.
    test.Click("layout.row.toggle");
    test.Expect("a click on the switch in a row flips it", [] { return State().toggle; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.row.toggle");
    test.KeyPress(ImGuiKey_Space);
    test.Expect("Space flips the focused switch back", [] { return !State().toggle; });
    test.KeyPress(ImGuiKey_Tab);
    test.KeyPress(ImGuiKey_RightArrow);
    test.Expect("the arrows move the segmented control in a row", [] { return State().segment == 1; });
    // The reset button: shown while modified, by mouse and by keyboard.
    test.Click("layout.row.slider");
    test.Expect("a click on the slider changes the level", [] { return State().level != kDefaultLevel; });
    test.Click("layout.row.reset");
    test.Expect("the reset button puts the level back", [] { return State().level == kDefaultLevel; });
    test.Click("layout.row.slider");
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.row.slider");
    test.KeyPress(ImGuiKey_RightArrow);
    test.Expect("the arrow key steps the level", [] { return State().level != kDefaultLevel; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.row.reset");
    test.KeyPress(ImGuiKey_Enter);
    test.Expect("Enter on the reset button puts the level back", [] { return State().level == kDefaultLevel; });
    test.Click("layout.row.large");
    test.Click("layout.row.small");
    test.Expect("the buttons of both sizes work in rows",
                [] { return State().largePresses == 1 && State().smallPresses == 1; });

    // Stack: the spacer puts the last button at the end; Tab follows the row; alignment and gap.
    test.Expect("the spacer puts the last button at the end of the stack",
                [] { return std::fabs(State().applyRight - State().actionsRight) < 0.5f; });
    test.Click("layout.stack.back");
    test.KeyPress(ImGuiKey_Tab);
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.stack.next");
    test.KeyPress(ImGuiKey_Enter);
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.stack.apply");
    test.KeyPress(ImGuiKey_Space);
    test.Click("layout.stack.apply");
    test.Expect("each button of the stack works by mouse and keyboard", [] {
        const LayoutState& s = State();
        return s.stackPresses[0] == 1 && s.stackPresses[1] == 1 && s.stackPresses[2] == 2;
    });
    test.Expect("the row between two spacers is centered", [] {
        const LayoutState& s = State();
        return s.centeredGaps[0] > 1.0f && std::fabs(s.centeredGaps[0] - s.centeredGaps[1]) <= 1.0f;
    });
    test.Click("layout.stack.change");
    test.Wait(2);
    test.Expect("with another label the row is centered again", [] {
        const LayoutState& s = State();
        return s.centeredLabel == 1 && s.centeredGaps[0] > 1.0f && std::fabs(s.centeredGaps[0] - s.centeredGaps[1]) <= 1.0f;
    });
    test.Do([] { State().stackAlign = 1; });
    test.Wait(3);
    test.Expect("centered, the three sizes share one center line", [] {
        const LayoutState& s = State();
        return std::fabs(s.sizeCenters[0] - s.sizeCenters[2]) < 1.0f && std::fabs(s.sizeCenters[1] - s.sizeCenters[2]) < 1.0f;
    });
    test.Click("layout.stack.align");
    test.KeyPress(ImGuiKey_RightArrow);
    test.Wait(3);
    test.Expect("aligned to the end, the small button ends on the large one's bottom", [] {
        const LayoutState& s = State();
        return s.stackAlign == 2 && s.sizeCenters[0] > s.sizeCenters[2];
    });
    test.Do([] { State().stackGap = 3; });
    test.Wait(2);
    test.Expect("the column takes the Loose gap", [] {
        const LayoutState& s = State();
        return std::fabs(s.columnTops[1] - s.columnTops[0] - facet::Px(facet::T().spacing.lg)) < 0.5f;
    });

    // Grid: one column, then two; the spanning cell starts a row of its own.
    test.Do([] { State().gridColumns = 1; });
    test.Wait(2);
    test.Expect("one column: every cell starts at one x",
                [] { return std::fabs(State().gridCellX[0] - State().gridCellX[1]) < 0.5f; });
    test.Click("layout.grid.columns");
    test.KeyPress(ImGuiKey_RightArrow);
    test.Wait(2);
    test.Expect("two columns: the second cell sits beside the first", [] {
        const LayoutState& s = State();
        return s.gridColumns == 2 && s.gridCellX[1] > s.gridCellX[0] + 1.0f && std::fabs(s.gridCellX[2] - s.gridCellX[0]) < 0.5f;
    });
    test.Do([] { State().gridColumns = 0; });

    // Flow: the tags work by mouse and keyboard; a line limit hides the rest behind the count chip.
    test.Click("layout.flow.0");
    test.Expect("a click selects the first tag", [] { return State().tags[0]; });
    test.KeyPress(ImGuiKey_Tab);
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.flow.1");
    test.KeyPress(ImGuiKey_Space);
    test.Expect("Space selects the focused second tag", [] { return State().tags[1]; });
    test.Expect("without a limit every tag shows", [] { return State().flowShown == kFlowTags; });
    test.Do([] {
        State().flowLines = 1;
        State().flowWidth = 50;
    });
    test.Wait(3);
    test.Expect("one line at half the width hides some tags",
                [] { return State().flowShown > 0 && State().flowShown < kFlowTags; });
    test.Do([] {
        State().flowLines = 0;
        State().flowWidth = 100;
    });

    // Dependent group: off, the content is disabled and Tab skips it; on, it works.
    test.Do([] {
        LayoutState& s = State();
        s.parentEnabled = false;
        s.childToggle = false;
        s.hideParent = false;
    });
    test.Wait(2);
    test.Click("layout.dep.child");
    test.Expect("a click on a disabled child does nothing", [] { return !State().childToggle; });
    test.Click("layout.dep.parent");
    test.Click("layout.dep.parent");
    test.Expect("the parent is off again", [] { return !State().parentEnabled; });
    test.KeyPress(ImGuiKey_Tab);
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.dep.hideparent");
    test.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    test.ExpectFocused("layout.dep.parent");
    test.KeyPress(ImGuiKey_Space);
    test.Expect("Space turns the parent on", [] { return State().parentEnabled; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.dep.child");
    test.KeyPress(ImGuiKey_Space);
    test.Expect("the child switch works while the parent is on", [] { return State().childToggle; });
    test.Click("layout.dep.hideparent");
    test.WaitSeconds(0.5f);
    test.Reveal("layout.dep.hidden");
    test.ExpectVisible("layout.dep.hidden");
    test.Click("layout.dep.hidden");
    test.Expect("the shown child of the second group works", [] { return State().hiddenToggle; });
    test.Click("layout.dep.hideparent");
    test.WaitSeconds(0.5f);
    test.ExpectNotVisible("layout.dep.hidden");

    // Split view: drag, keys, collapse, reset and Escape.
    test.Do([] {
        LayoutState& s = State();
        s.splitWidth = 100;
        s.splitRatio = 0.4f;
        s.splitPresses = 0;
    });
    test.Reveal("layout.split.divider");
    test.Wait(2);
    // The offsets go along both axes: in a Compact width the panes stack and the divider moves on y.
    test.Drag({T::Item("layout.split.divider"), T::Item("layout.split.divider").Offset(60.0f, 60.0f)}, 0.3f);
    test.Expect("dragging the divider widens the first pane", [] { return State().splitRatio > 0.42f; });
    test.DoubleClick("layout.split.divider");
    test.ExpectNear("a double click goes back to the first ratio", [] { return State().splitRatio; }, 0.4, 0.001);
    test.Click("layout.split.first");
    test.Expect("the button of the first pane works", [] { return State().splitPresses == 1; });
    test.KeyPress(ImGuiKey_Tab);
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.split.divider");
    test.KeyPress(ImGuiKey_End);
    test.Expect("End moves the focused divider to the second pane's minimum", [] { return State().splitRatio > 0.5f; });
    test.Do([] { State().endRatio = State().splitRatio; });
    test.KeyPress(ImGuiKey_Enter);
    test.Expect("Enter collapses the first pane", [] { return State().splitRatio == 0.0f; });
    test.KeyPress(ImGuiKey_Enter);
    test.Expect("Enter brings it back", [] { return State().splitRatio == State().endRatio; });
    test.KeyPress(ImGuiKey_Home);
    test.Expect("Home moves the divider to the first pane's minimum",
                [] { return State().splitRatio > 0.0f && State().splitRatio < State().endRatio; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.split.second");
    test.KeyPress(ImGuiKey_Enter);
    test.Expect("Tab goes on to the second pane, whose button works", [] { return State().splitPresses == 2; });
    test.Do([] { State().splitRatio = 0.4f; });
    test.Wait(2);
    test.Reveal("layout.split.divider");
    test.WaitSeconds(0.4f);
    test.MouseMove(T::Item("layout.split.divider"));
    test.MouseDown();
    test.MouseMove(T::Item("layout.split.divider").Offset(80.0f, 80.0f));
    test.MouseMove(T::Item("layout.split.divider").Offset(40.0f, 40.0f));
    test.KeyPress(ImGuiKey_Escape);
    test.MouseUp();
    test.ExpectNear("Escape during a drag puts the ratio back", [] { return State().splitRatio; }, 0.4, 0.001);
    // List and detail: an entry opens the detail; in a Compact width the back button returns.
    test.Do([] {
        LayoutState& s = State();
        s.listDetailNarrow = false;
        s.detailOpen = false;
        s.entry = 0;
        s.detailPresses = 0;
    });
    // The panes are skipped while out of sight, so the row above them is revealed first.
    test.Reveal("layout.ld.narrow");
    test.WaitSeconds(0.4f);
    test.Click("layout.ld.entry.2");
    test.Expect("an entry opens its detail", [] { return State().detailOpen && State().entry == 2; });
    test.Click("layout.ld.detail");
    test.Expect("the detail's button works", [] { return State().detailPresses == 1; });
    test.Do([] { State().listDetailNarrow = true; });
    test.Wait(3);
    test.Click("layout.ld.back");
    test.Expect("in a Compact width the back button returns to the list", [] { return !State().detailOpen; });
    // Keyboard only: from the narrow switch, Tab enters the list; Enter opens the detail.
    test.Do([] { State().listDetailNarrow = false; });
    test.Wait(2);
    test.Click("layout.ld.narrow");
    test.Expect("the switch narrows the region", [] { return State().listDetailNarrow; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.ld.narrow");
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.ld.entry.0");
    test.KeyPress(ImGuiKey_Enter);
    test.Wait(3);
    test.ExpectFocused("layout.ld.back");
    test.KeyPress(ImGuiKey_Enter);
    test.Expect("Enter on the focused back button returns to the list", [] { return !State().detailOpen; });
    test.Do([] { State().listDetailNarrow = false; });

    // Panels: a divider moves room between two neighbours; headers fold and unfold, also by keyboard.
    test.Do([] {
        LayoutState& s = State();
        s.panelSizes[0] = 0.25f;
        s.panelSizes[1] = 0.5f;
        s.panelSizes[2] = 0.25f;
        s.panelPresses = 0;
    });
    test.Reveal("layout.panels.1");
    test.WaitSeconds(0.4f);
    test.Drag({T::Item("layout.panels.divider"), T::Item("layout.panels.divider").Offset(40.0f, 40.0f)}, 0.3f);
    test.Expect("dragging a divider moves room between its two neighbours only", [] {
        const LayoutState& s = State();
        return s.panelSizes[0] > 0.26f && std::fabs(s.panelSizes[0] + s.panelSizes[1] - 0.75f) < 0.001f &&
               s.panelSizes[2] == 0.25f;
    });
    test.Click("layout.panels.0");
    test.WaitSeconds(0.5f);
    test.Expect("a click on the header collapses the first panel", [] { return !State().panelOpen[0]; });
    test.Click("layout.panels.0");
    test.WaitSeconds(0.5f);
    test.Expect("the strip's button expands it again", [] { return State().panelOpen[0]; });
    // Keyboard: from the middle panel's button back to the divider and the first header. The panel's
    // content is skipped while out of sight, so its header is revealed first.
    test.Reveal("layout.panels.1");
    test.WaitSeconds(0.4f);
    test.Click("layout.panels.button");
    test.Expect("the middle panel's button works", [] { return State().panelPresses == 1; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.panels.button");
    test.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    test.ExpectFocused("layout.panels.divider");
    test.Do([] { State().panelSizes[0] = 0.25f; State().panelSizes[1] = 0.5f; });
    test.Wait(2);
    test.KeyPress(ImGuiKey_End);
    test.Expect("End on the focused divider moves room to the first panel", [] {
        const LayoutState& s = State();
        return s.panelSizes[0] > 0.25f && std::fabs(s.panelSizes[0] + s.panelSizes[1] - 0.75f) < 0.001f;
    });
    test.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    test.ExpectFocused("layout.panels.0");
    test.KeyPress(ImGuiKey_Enter);
    test.WaitSeconds(0.5f);
    test.Expect("Enter on the focused header collapses the panel", [] { return !State().panelOpen[0]; });
    test.KeyPress(ImGuiKey_Enter);
    test.WaitSeconds(0.5f);
    test.Expect("Enter on the focused strip button expands it", [] { return State().panelOpen[0]; });

    // Item grid: mouse selection and activation, then the keyboard; the states replace the tiles.
    test.Do([] {
        LayoutState& s = State();
        s.tileState = 0;
        s.tileSelection.Clear();
        s.activatedTile = -1;
    });
    test.Reveal("layout.tiles.before");
    test.WaitSeconds(0.4f);
    // The first line holds at least two tiles at every size the selftest runs at.
    test.Click("layout.tiles.0");
    test.Expect("a click selects one tile",
                [] { return State().tileSelection.Size == 1 && State().tileSelection.Contains(0); });
    test.KeyDown(ImGuiMod_Ctrl);
    test.Click("layout.tiles.1");
    test.KeyUp(ImGuiMod_Ctrl);
    test.Expect("Ctrl and a click add a tile",
                [] { return State().tileSelection.Size == 2 && State().tileSelection.Contains(1); });
    test.DoubleClick("layout.tiles.1");
    test.Expect("a double click activates a tile", [] { return State().activatedTile == 1; });
    test.Click("layout.tiles.before");
    test.Expect("the button before the grid clears the selection", [] { return State().tileSelection.Size == 0; });
    test.KeyPress(ImGuiKey_Tab);
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.tiles.1");
    test.KeyPress(ImGuiKey_LeftArrow);
    test.Expect("an arrow key moves the focus and the selection to the tile before",
                [] { return State().tileSelection.Size == 1 && State().tileSelection.Contains(0); });
    test.KeyPress(ImGuiKey_Enter);
    test.Expect("Enter activates the focused tile", [] { return State().activatedTile == 0; });
    test.KeyPress(ImGuiKey_Tab);
    test.ExpectFocused("layout.tiles.after");
    test.Do([] { State().tileState = 2; });
    test.Wait(2);
    test.Expect("while loading the grid shows its state instead of tiles", [] { return !State().gridOpen; });
    test.Do([] { State().tileState = 0; });
    test.Wait(2);
    test.Expect("ready again, the tiles are back", [] { return State().gridOpen; });

    test.Reveal("layout.split.vertical");
    test.WaitSeconds(0.4f);
    test.Drag({T::Item("layout.split.vertical"), T::Item("layout.split.vertical").Offset(0.0f, 20.0f)}, 0.3f);
    test.Expect("the vertical divider drags along y", [] { return State().splitVertical > 0.5f; });
}
