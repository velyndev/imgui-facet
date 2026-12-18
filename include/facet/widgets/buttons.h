#pragma once

// Buttons: push buttons with variants, icon buttons, copy buttons, links and toggle button
// groups.
//
// The declarations follow docs/api-conventions.md; widgets/common.h holds the types shared
// with other families. Every widget of the family is implemented; its entry in
// docs/widgets/buttons.md describes what it does and ends with its status.
//
// Common to every widget here:
//   - Activation is a click released inside, Enter or Space while focused, or the gamepad
//     activate button; the bool result is true on that frame.
//   - Disabled: ImGui::BeginDisabled. The button is then not a Tab stop and returns false.
//   - Lengths are design units (multiplied by Px()); `size` picks the control height token.
//   - The label follows Dear ImGui's "##" and "###" rules; nothing else keys the id.

#include <span>

#include <imgui.h>

#include "facet/core/icons.h"
#include "facet/widgets/common.h"

namespace facet
{

// --- Button -----------------------------------------------------------------------------------

enum class ButtonVariant
{
    Secondary,    // neutral fill; the default
    Primary,      // accent fill; one primary action per view
    Plain,        // text only, a fill on hover and press
    Destructive,  // destructive tone, for actions that delete or reset
};

struct ButtonOptions
{
    ButtonVariant variant = ButtonVariant::Secondary;
    Icon icon;                          // leading icon; none by default
    ControlSize size = ControlSize::Inherit;
    float width = 0.0f;                 // units; 0 fits the label, kFill fills, < 0 fills minus that much
    bool loading = false;               // spinner in place of the icon, width kept, not activatable
};

// A push button showing the visible label part, with the icon in front of it. Returns true on
// the frame it is activated. Default width: its content; text in ControlTextStyle(size). In a
// width narrower than its content the label ends in an ellipsis, and the whole label shows as a
// tooltip on hover and on keyboard focus. An empty visible label with an icon draws an
// icon-only button one control height square (prefer IconButton, which also shows a tooltip).
// While `loading`, the spinner takes the icon's place, or the label's place in a button without
// an icon; the width stays, hover and press show nothing and activation returns false, but the
// button stays a Tab stop so the focus does not jump. Keeps only the hover, press and focus
// animations under its id. A null label is treated as "".
bool Button(const char* label, const ButtonOptions& options = {});
// The size Button(label, options) has in this frame, in pixels at the current scale, without
// submitting it: for a layout that needs the size of a control before it draws it (a row centered
// by hand, a column as wide as its widest button). The width is the content's with
// `options.width` 0 and the set width above 0; for a width that fills (kFill or below 0), which
// depends on where the button stands, it is the content's as well, the least the button needs.
// ImGui::SetNextItemWidth and a pushed item width are not read. {0, 0} outside a frame. (since 0.1)
ImVec2 MeasureButton(const char* label, const ButtonOptions& options = {});

// --- IconButton -------------------------------------------------------------------------------

struct IconButtonOptions
{
    ButtonVariant variant = ButtonVariant::Plain;
    bool selected = false;              // shows the on look; the caller flips it on activation
    ControlSize size = ControlSize::Inherit;
    bool loading = false;               // spinner in place of the icon; not activatable
    float iconSize = 0.0f;              // units; 0 for the icon size of `size` (since 0.1)
};

// A square button one control height wide showing only `icon`. The visible label part is
// required: it is the tooltip (on hover and on keyboard focus) and the accessible name; an
// empty visible part asserts. Returns true on activation. For a latched tool (pin, lock), pass
// `selected` and flip the caller's flag when the result is true.
bool IconButton(const char* label, Icon icon, const IconButtonOptions& options = {});

// --- CopyButton -------------------------------------------------------------------------------

struct CopyButtonOptions
{
    ButtonVariant variant = ButtonVariant::Plain;
    bool iconOnly = true;               // shows the icon; the visible label part becomes the tooltip
    ControlSize size = ControlSize::Inherit;
};

// A button that copies `text` (UTF-8, read during the call) to the clipboard through
// ImGui::SetClipboardText when activated. For a moment afterwards it shows the check icon and
// Strings::copied. The visible label part is the tooltip and the accessible name; an empty
// visible part uses Strings::copy. Returns true on the frame it copied. A null `text` draws the
// button disabled and returns false. Default width: one control height, or its content with
// iconOnly off. Keeps the time of the last copy under its id.
bool CopyButton(const char* label, const char* text, const CopyButtonOptions& options = {});

// --- Link -------------------------------------------------------------------------------------

struct LinkOptions
{
    const char* url = nullptr;          // read during the call; tooltip, and opened on activation
    bool visited = false;               // draws the visited look; the caller tracks visits
    ControlSize size = ControlSize::Inherit;
};

// The visible label in the accentText token, underlined on hover and focus, as one item the
// width of its text. Returns true on activation. With `url`, activation also asks Dear ImGui to
// open it (ImGui::GetPlatformIO().Platform_OpenInShellFn, as ImGui::TextLinkOpenURL does) and a
// trailing external-link icon marks it. Keeps no state.
bool Link(const char* label, const LinkOptions& options = {});

// --- ToggleButtonGroup ------------------------------------------------------------------------

struct ToggleButtonGroupOptions
{
    bool iconOnly = true;               // buttons show the item icons; labels become tooltips
    bool allowEmpty = false;            // index overload: activating the selected button writes -1
    ControlSize size = ControlSize::Inherit;
    float width = 0.0f;                 // units; 0 fits the buttons; buttons that do not fit move into a "more" menu
    bool readOnly = false;
    bool mixed = false;                 // no button shows the on look until an edit
};

// A row of latched toolbar buttons joined into one group, one button per item. Each button is
// its own Tab stop; Space or Enter toggles the focused one. Items with `disabled` are drawn
// disabled and skipped. The visible label part is drawn in front of the buttons inside the
// width (docs/api-conventions.md, rule 6); "##name" hides it, for example in a toolbar. The item
// queries describe the whole group (rule 11).
//
// Independent latches: `selected` holds one flag per item. Extra flags are ignored; items
// without a flag read as off and their buttons are drawn disabled. Activating a button flips
// its flag. Returns true when a flag was written.
bool ToggleButtonGroup(const char* label, std::span<bool> selected, std::span<const ChoiceItem> items,
                       const ToggleButtonGroupOptions& options = {});

// Exclusive latch: *index is the selected item, -1 for none. Activating a button writes its
// index, or -1 with allowEmpty when it was already selected. Returns true when *index was
// written. An out-of-range value shows no button on and is written only by an edit.
bool ToggleButtonGroup(const char* label, int* index, std::span<const ChoiceItem> items,
                       const ToggleButtonGroupOptions& options = {});

// The same two forms for text buttons with labels only. Items without icons have nothing else
// to show, so these overloads always draw the labels and ignore iconOnly.
bool ToggleButtonGroup(const char* label, std::span<bool> selected, std::span<const char* const> items,
                       const ToggleButtonGroupOptions& options = {});
bool ToggleButtonGroup(const char* label, int* index, std::span<const char* const> items,
                       const ToggleButtonGroupOptions& options = {});

} // namespace facet
