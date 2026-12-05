# Changelog

What changed in Facet, newest first. Versions follow `FACET_VERSION` in
`include/facet/core/version.h`. Until 1.0 the public API may change between minor versions.

## Unreleased (0.1.0)

The first public state of the library. There is no tagged release yet.

- **Core:** theme tokens with a light and a dark preset, animated theme switches, an accent color
  set at run time, an increased contrast variant, design units with three scale modes, motion
  that follows the Windows animation setting, text styles on Segoe UI loaded from Windows.
- **Effects, images and icons:** soft shadows, backdrop blur for Direct3D 11, image and SVG
  loading with generational handles, an embedded icon set and an icon registry for SVG files.
- **Widgets:** fourteen families, all ready: buttons, selection, lists, sliders, inputs, pickers,
  navigation, containers, layout, overlays, display, charts, media and composites. Each widget is
  documented under `docs/widgets/`.
- **Rows with several controls:** a horizontal stack in the control slot of a settings row puts
  controls side by side at their own widths, for example a switch, its color and a button that
  opens more options. Fields in such a row share the width the other controls leave.
- **Scrolling:** content that scrolls ends before the scrollbar instead of running under it. The
  gutter is `scroll.barInset`, the hovered bar width and the new `scroll.barGap` token. An idle
  scrollbar dims to `scroll.barRestOpacity` instead of hiding.
- **Test app:** `facet_demo` with a page per family, a theme editor that exports its edits as
  C++, an overlay mode, and capture and selftest modes.
- **Build:** CMake presets for Visual Studio 2026 (x64 and x86) and Ninja, a consumer example
  that builds against its own Dear ImGui target, doctest unit tests and a GitHub Actions workflow.

- **Glass shells:** cards and the sidebar inside a glass shell fill with the `fill[2]` wash instead
  of the opaque `bgSecondary`, so the blur shows through them, and scroll areas inside a glass
  shell no longer fade their edges into the black window background.
- **Settings rows:** `SettingsRowOptions::controlAlign` puts compact controls at the end (or the
  middle) of the control column while fields still fill it.
- **Sliders:** the value text stays beside a track down to the new `metrics.minSliderTrack` token
  (64) instead of `layout.minRowControl` (128), so a range slider in a narrow column keeps its
  numbers.
- **Key binds and accounts:** `KeybindCaptureOptions::compact` makes a key chip as wide as its
  chord; `UserChipOptions::readOnly` shows the account without acting as a button.
- **Fixed:** a dropdown or another popup level opened without focus showed behind its window
  from its second opening on, once a click had brought that window to the front.
- **Fixed:** a shell with `resizable` off kept a size saved while it was resizable; it now always
  has its `initialSize` and only its place is restored. The overlay docs show how a shell's close
  button hides the menu with the fade-out.
- **Fixed:** a shell's content sat `spacing.lg` from its sides and bottom but closer under the title
  bar; it now has `spacing.lg` on all four sides.
- **Fixed:** a popover's arrow on glass showed the unblurred scene under the tint and read darker
  than the popover; it now has the popover's blurred material.
- **Range sliders:** the unit both values share is written once ("40" and "120 ms" either side of
  the bar), which gives the track the room the repeated unit took; `RangeSliderOptions::compactValue`
  sets the values in Caption text for a longer track in a narrow column. A read-only user chip
  draws no pill, so it lines up with the surface it sits on. The bar between the two values is as
  long as a hyphen, and the slider knob token `metrics.sliderKnobSize` is 14 instead of 18.
- **Glass:** a menu or dropdown list opened on glass (a glass shell or a popover) takes the glass,
  and a color well's picker is a glass popover with the popover padding.
- **Grouped surfaces:** cards and the sidebar on a shell without glass fill with the `fill[2]` wash
  laid over the shell's surface, one step up from it as on glass, instead of the darker `bgSecondary`.
- **Segmented controls:** no dividers between the segments.
- **Shells and cards:** `ShellOptions::title` Brand shows the app's mark and name: a larger icon
  in the accent color and the title in Title1; `CardOptions::padding` sets a card's padding.
- **Fixed:** glass that a popup's open or close motion moved sampled the backdrop where it was
  drawn instead of where it showed, so the blur inside the popup slid while it scaled.
- **Fixed:** a settings row with `controlAlign` showed its controls at the start of the slot for one
  frame whenever it had no measurement (its first frame, and after its state was dropped while out
  of sight, so every time a page or popover was shown again after a while); it now draws them only
  once their place is known.
- **Fixed:** the list of a compact dropdown (a color picker's model menu) was as narrow as the field
  and showed no labels; a dropdown list is now at least `layout.minRowControl` wide. In ColorInputs
  the `#` of the hex field stood in a settings row's label column, far from the field; it now sits
  right in front of it.
- **Fixed:** the settings search's reveal fill ended at the row's last control and started only
  `spacing.xs` before its label; it now reaches `spacing.sm` past both. A toast's icon sat on the
  middle of its title's line box, above the letters; it now sits on the middle of their capitals.
- **Glass and color:** every popup level opened on glass takes the glass (menus, dialogs,
  tooltips), and `SetToastGlass` puts the toasts on glass. `ColorWellOptions::inputModel` and
  `inputModelSwitch` (and the same in `ColorPickerOptions`) choose the fields under the picker and
  hide the model menu. `IconButtonOptions::iconSize` sets the glyph size.

Known limitation: a popup level taller than its room and the multiline text of `TextArea` still
show Dear ImGui's own scrollbar instead of Facet's overlay scrollbar.
