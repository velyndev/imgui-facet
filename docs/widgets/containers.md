# Containers

The floating shell, the app frame and its title bar, the overlay controller, mini windows, tool and
status bars, accordions, disclosures, cards, group boxes, scroll areas, virtual lists and the
inspector pane, declared in `facet/widgets/containers.h`. Every declaration follows
[the API conventions](../api-conventions.md); the header comments are the full reference. See
[the widget index](../widgets.md) for the other families.

Each entry below ends with the widget's status. A **planned** widget is declared and callable: it
draws a dashed placeholder with its name, returns the neutral result and never writes a value.
Containers whose content sits in the page show that content inside the placeholder; layers (the
shell, the mini window) open nothing and show one placeholder line while the caller asks for them.
A **ready** widget works as its header describes.

When End is called: a Begin that returns `void` always lays out its content and its End is always
called. A Begin that returns `[[nodiscard]] bool` may skip its content, and its End is called only
after true. Every pair has a scope class with the same rule. Every ready container leaves Dear
ImGui's id, group, clip rect, item flag and window stacks as it found them on every path (open,
closed, collapsed, clipped away, disabled, nested in itself, called outside a frame), and an End
without its Begin is reported by name and changes nothing.

## Widgets

### BeginShell

```cpp
[[nodiscard]] bool BeginShell(const char* label, bool* open, const ShellOptions& options = {});
void EndShell();
class ShellScope;
```

A floating, resizable menu window that Facet draws itself. Like `ImGui::Begin` it makes a top-level
window (the label is its Dear ImGui window name, with the usual `##` and `###` rules), also when it
is called while another window is being submitted, so a page may open one from its own code.

- **Look.** The surface is glass with its shadow (`glass`, the default), or the opaque elevated
  surface with the elevation shadow and a hairline where blur is off or unavailable. The title bar
  (`containers.titleBarHeight`) shows the optional `icon`, the visible label part in Headline (cut
  with an ellipsis and shown in full as a tooltip on hover) and, when `open` is not null, a close
  button named by `Strings::close`. With `title` Brand, for the shell that is the app itself, the
  icon is larger and in accent and the title is in Title1, both at the leading end. A hairline divides it from the content.
- **Moving.** Dragging the free part of the title bar moves the shell (`movable`). While dragged it
  snaps to the display edges and corners within `spacing.lg` (`snapToEdges`).
- **Resizing.** Bands of `containers.resizeBorder` along every edge and a square of twice that in
  every corner resize it (`resizable`), with the resize cursors; the opposite edges stay where they
  are. Facet's grip marks the bottom-right corner and brightens while a band is hovered or held. The
  bands lie inside the window, so the pointer over them is over the shell and never reaches what is
  behind it. The size stays within `minSize` (0: the title bar and one control row inside the
  padding, and at least `containers.shellMinSize`) and `maxSize` (0: the display).
- **Place and size.** The first place is the display center (`centered`) or the display corner of
  `corner`, at `initialSize` (0: `containers.shellSize`). Position and size are kept in design units, the position relative to the display's work
  area, under the window name, and with `persist` saved in Dear ImGui's ini file: the shell reopens
  at the same place and apparent size at any scale and after a restart. With `keepInDisplay` it is
  clamped into the display every frame, so a smaller display or a larger scale brings it back.
  Without `resizable` only the place comes back: the size is always `initialSize`, also over a size
  saved while the shell was still resizable.
- **Collapsing.** With `collapsible`, a double click on the title bar collapses the shell to its
  title bar and back; `BeginShell` returns false while it is collapsed. The state is saved with the
  place.
- **Closing.** The close button writes `*open = false`; so does Escape with `closeOnEscape`, once
  nothing above the shell takes Escape (rule 8 of the conventions). The caller writes true to open it.
  `BeginShell` returns false as soon as `*open` is false, so a shell inside an overlay gets a flag of
  its own: the overlay's `visible` flag would end the shell before the overlay's fade-out. When the
  shell closes, the caller hides the overlay, which then fades the shell out (see the usage example).
- **Content.** Below the title bar the content is a scroll area of the scroll core (overlay
  scrollbar, smooth wheel, edge fades on the opaque surface) inset by the resize bands (none
  without `resizable`), `spacing.lg` from all four edges, the title bar's hairline included. Keyboard navigation reaches every item inside; content ids are under the
  shell's window. On glass the content is a translucent surface: grouped surfaces inside it (cards,
  the sidebar) fill with the `fill[2]` wash instead of `bgSecondary`, so the blur shows through them
  as through the shell, and scroll areas inside draw no edge fades, which need an opaque color.

`BeginShell` returns false while closed, collapsed or skipped by Dear ImGui (it then ends its window
itself); call `EndShell` only after true. Moving and resizing take the mouse only; the keyboard
reaches the close button and the content. Status: ready.

### BeginAppFrame

```cpp
[[nodiscard]] bool BeginAppFrame(const char* id, const AppFrameOptions& options = {});
void EndAppFrame();
class AppFrameScope;
FrameHit AppFrameHitTest(ImVec2 point);
bool AppFrameWindowMessage(void* window, unsigned int message, std::uintptr_t wParam, std::intptr_t lParam,
                           std::intptr_t* result);
ImVec2 AppFrameMinSize();
ImVec2 AppFrameMaxSize();
void SaveAppFramePlacement(const char* id, const FramePlacement& placement);
bool LoadAppFramePlacement(const char* id, FramePlacement* placement);
```

The root surface of a borderless desktop app. The host calls it once per frame outside every window,
so the widget gallery does not show it; the example below has the host code.

- **Surface.** An undecorated Dear ImGui window that covers the main viewport, drawn in bg, without
  padding (a title bar submitted first sits at the very top), and kept behind every other window: it
  never comes to the front when it takes focus. `BeginAppFrame` returns false while the viewport has
  no area (the host window is minimized); call `EndAppFrame` only after true.
- **Hit test.** `AppFrameHitTest(point)` answers from the last finished frame, so the host can call
  it from its window procedure between frames. A band of `resizeBorder` units (0:
  `containers.resizeBorder`) along the edges reports the edges, and the corners reach twice the band
  along each edge; with `hostMaximized` there is no band. Inside a title bar of the frame the window
  buttons report `MinimizeButton`, `MaximizeButton` and `CloseButton`, the caller's items `Client`
  and the free area `Caption`; everything else is `Client`, also outside the frame and before its
  first frame. A point that another window (a popup, a tooltip, a floating window) covered in the
  last frame is `Client` too, also in the resize band, so the drag region and the band never take a
  click meant for that window.
- **Size limits.** `AppFrameMinSize` and `AppFrameMaxSize` return `minSize` and `maxSize` of the last
  frame in pixels at the current scale, {0, 0} where none was set.
- **Placement.** `SaveAppFramePlacement` stores a `FramePlacement` under the id (hashed alone) in
  Facet's part of the Dear ImGui ini file; `LoadAppFramePlacement` reads it back and returns false
  when nothing was saved or the ini file was not read yet.

Status: ready.

### BeginTitleBar

```cpp
void BeginTitleBar(const char* label, const TitleBarOptions& options = {});
void EndTitleBar();
WindowButton TitleBarButtonPressed();
class TitleBarScope;
```

A title row of `containers.titleBarHeight` (or `height`), filling the available width unless `width`
is set.

- **Leading.** The optional `icon`, the visible label part as the title in Headline and the optional
  `detail` in Footnote and labelSecondary. Where the items begin the title ends in an ellipsis and
  shows in full as a tooltip on hover; the detail gives way first.
- **Trailing.** Items submitted between `BeginTitleBar` and `EndTitleBar` form a group that is
  vertically centered on the bar and ends before the window buttons; use `ImGui::SameLine` between
  items as in any row. The group's width is known only once its items are submitted, so the bar
  moves what they drew to its place at `EndTitleBar` and draws the title after them: items that
  are new or change their width stand in their place in that same frame. With
  `windowButtons`, three square plain buttons follow: minimize, maximize (restore while `maximized`)
  and close, named by `Strings::minimize`, `Strings::maximize`, `Strings::restore` and
  `Strings::close` in their tooltips. The close button takes the destructive fill on hover and press,
  because it closes the window. The buttons are Tab stops and activate with a click, Enter or Space;
  `TitleBarButtonPressed` returns the one activated in the last `EndTitleBar` of the frame, or `None`.
- **Caption.** The free area of the bar (everything but the items and the buttons) is what
  `AppFrameHitTest` reports as `Caption`. The bar itself does not move a window.
- **States.** Inside `ImGui::BeginDisabled` the title draws in labelTertiary and the buttons do
  nothing.

`EndTitleBar` is always called; after it the bar is one item of its whole size. Status: ready.

### BeginOverlay (overlay controller)

```cpp
[[nodiscard]] bool BeginOverlay(const char* id, bool* visible, const OverlayOptions& options = {});
void EndOverlay();
class OverlayScope;
bool OverlayWantsMouse();
bool OverlayWantsKeyboard();
bool OverlayHitTest(ImVec2 point);
int GetOverlayInputRegions(std::span<ScreenRegion> regions);
```

The controller of an overlay menu, for a menu drawn over a game or another app. The host calls it
once per frame outside every window.

- **Menu.** The windows Dear ImGui begins between `BeginOverlay` and `EndOverlay` (shells, other
  windows, their popups) form the menu. `BeginOverlay` returns false once the menu is fully hidden
  and when `visible` is null; call `EndOverlay` only after true.
- **Fade.** When `*visible` turns true the menu fades in, when it turns false it fades out, over
  `motion.durationStandard` (at once with reduced motion). The fade is applied to every vertex of the
  menu's windows, so Facet's drawing fades with Dear ImGui's. While it fades out the menu takes no
  mouse or keyboard input and the keyboard focus leaves it.
- **Toggle.** `toggleShortcut`, a shortcut the host registered (`core/input.h`), flips `*visible`
  when it fires; otherwise the caller writes the flag.
- **Scrim.** With `scrim`, the scene behind the menu is dimmed with the scrim color while the menu
  shows, fading with it.
- **Input.** The windows that take input in a frame are recorded for the host: the menu's root
  windows while it is visible and not fading out, and mini windows that are not click-through.
  `OverlayHitTest(point)` tells whether a point (pixels, main viewport) lies on one of them in the
  last frame, `GetOverlayInputRegions` writes their rectangles (up to 32 are kept) and returns how
  many there were. `OverlayWantsMouse` is `io.WantCaptureMouse` limited to those windows (and to a
  drag that started on one), `OverlayWantsKeyboard` is `io.WantCaptureKeyboard` while one of them has
  the keyboard focus; both are false while the menu is hidden.

Status: ready.

### BeginMiniWindow

```cpp
[[nodiscard]] bool BeginMiniWindow(const char* label, bool* pinned, const MiniWindowOptions& options = {});
void EndMiniWindow();
class MiniWindowScope;
```

A compact panel for an overlay host, called outside every window and outside `BeginOverlay`.

- **Showing.** It shows while the overlay menu shows (also while it fades), and while `*pinned` is
  true also when the menu is hidden. A null `pinned` means never pinned and no pin button.
- **Look.** A top-level window that sizes itself to its content (or is `width` units wide) on the
  opaque elevated surface of elevation 1 with its shadow, the card radius and `spacing.md` padding.
  While the menu shows it has a title row: the optional `icon`, the visible label part in Headline
  (cut with an ellipsis and a tooltip when `width` is set) and, at the trailing edge, the pin button
  named by `Strings::pin`, or `Strings::unpin` while pinned, which flips `*pinned`.
- **Click-through.** Pinned while the menu is hidden it shows only its content, and with
  `clickThrough` (the default) it takes no mouse or keyboard input, so the game or app behind it
  keeps both; it is then not part of the overlay's input regions. Otherwise it takes input and is.
- **Moving.** While the menu shows, dragging the title row moves it. Its position is kept in design
  units under its name (saved in the ini file with `persist`) and clamped into the display; the
  first position is the display's top-left corner inside `overlay.viewportMargin`.

`BeginMiniWindow` returns false while hidden; call `EndMiniWindow` only after true. It appears and
disappears with the menu's state at once, without a fade of its own. Status: ready.

### BeginToolbar

```cpp
void BeginToolbar(const char* id, const ToolbarOptions& options = {});
void EndToolbar();
bool ToolbarButton(const char* label, Icon icon, const ToolbarButtonOptions& options = {});
void ToolbarSeparator();
void ToolbarSpacer();
class ToolbarScope;
```

A row of plain tool buttons at one control height (`size`), filling the available width unless
`width` is set.

- **Buttons.** `ToolbarButton` returns true when it is activated: a click, Space or Enter while it
  has keyboard focus, or its row in the more menu. An icon-only button (the default) is square and
  shows its visible label as a tooltip on hover and keyboard focus; with `iconOnly` off it shows the
  icon and the label. `selected` shows the on look (the accent's subtle fill under accent text, so it
  does not rely on the fill alone); the caller flips its state on activation. Outside a toolbar a
  tool button is a plain button of its own.
- **Groups.** `ToolbarSeparator` draws a hairline between groups. `ToolbarSpacer` is flexible space:
  the items after the last spacer sit at the trailing end.
- **Overflow.** When the buttons do not fit, the ones with the lowest `priority` move into a menu
  behind a more button at the trailing end; among equal priorities the button furthest to the end
  goes first. A separator shows only with a visible item on each side, so a row never starts or ends
  with one. The menu lists the hidden buttons in toolbar order with their icons (a check mark for a
  selected one), and a row activates the same action: the button's call returns true on the frame
  after the row was chosen. A hidden button comes back once the row fits it with `spacing.lg` to
  spare, so a slowly resized window does not make it blink. The widths are those of the last frame,
  kept under the id; in the first frame a button shows while it fits.
- **Keys.** Each button and the more button are Tab stops; Left and Right move along the row
  (Dear ImGui keyboard navigation). Enter, Space or a click opens the menu, whose rows take Up,
  Down, Enter and Escape; closing it returns the focus to the more button.
- **Other widgets** submitted between `BeginToolbar` and `EndToolbar` sit on the row after the
  previous item and never overflow; their width is taken off the room the buttons have.
- **States.** A button inside `ImGui::BeginDisabled` draws in labelTertiary, is not a Tab stop and
  never returns true, also from the menu, where its row is disabled.

`EndToolbar` is always called; after it the toolbar is one item of its full width. Up to 48 buttons
and separators per toolbar take part in the overflow; later ones show while they fit and never move
into the menu. Status: ready.

### BeginStatusBar

```cpp
void BeginStatusBar(const char* id, const StatusBarOptions& options = {});
void EndStatusBar();
void StatusItem(const char* text, const StatusItemOptions& options = {});
class StatusBarScope;
```

A strip of `containers.statusBarHeight` on bgSecondary with a separator hairline along its top,
filling the available width unless `width` is set. Not interactive.

- **Segments.** `StatusItem` lays out one segment after the previous one from the leading edge,
  `spacing.lg` apart: the `icon` in the segment's `tone` color, or without an icon a status dot in
  the tone (none for Neutral), then the text in Footnote and labelSecondary. The text is read during
  the call.
- **Narrow.** Segments that do not fit are hidden, the lowest `priority` first and among equal
  priorities the one furthest to the end, with the widths of the last frame kept under the id. A
  hidden segment returns once it fits with `spacing.lg` to spare. A single segment wider than the
  whole bar is cut with an ellipsis and shows in full as a tooltip on hover.
- **Other widgets** submitted between `BeginStatusBar` and `EndStatusBar` sit after the previous
  segment and are never hidden; their width is taken off the room of the segments.
- **States.** Inside `ImGui::BeginDisabled` the segments draw in labelTertiary.

`EndStatusBar` is always called; after it the bar is one item of its whole size. Outside a status
bar a `StatusItem` is a line of its own at the cursor. Status: ready.

### BeginAccordion

```cpp
void BeginAccordion(const char* id, const AccordionOptions& options = {});
void EndAccordion();
[[nodiscard]] bool BeginAccordionSection(const char* label, const AccordionSectionOptions& options = {});
void EndAccordionSection();
class AccordionScope;
class AccordionSectionScope;
```

A stack of sections. Each section is a header row (a chevron, the optional `icon`, the title in
Headline and the optional `detail` at the end in labelSecondary) over content that opens and closes
with an animated height; a hairline separates the sections.

- **Opening.** A click, Enter or Space on a header toggles its section. `defaultOpen` sets the state
  the first time a section appears; `ImGui::SetNextItemOpen` before `BeginAccordionSection` opens or
  closes it (`ImGuiCond_Always` every time, the other conditions only while nothing is known yet).
  With `singleOpen`, opening a section closes the others. The open states are kept under the
  section ids, which are scoped by the accordion id, and saved in the Dear ImGui ini file.
- **Motion.** The height eases over `motion.durationStandard`. While it moves, the content is clipped
  at the animated height and a closing section takes no keyboard focus; once a section is open and
  settled nothing is clipped, so focus rings show whole. With reduced motion a section opens and
  closes at once. The scroll position of the window around it is not touched.
- **Keys.** Tab reaches every header and the content of open sections. On a focused header, Up and
  Down move to the previous or next header and Home and End to the first and last, skipping the
  content in between.
- **Layout.** The accordion fills the available width unless `width` is set; the content of a
  section is indented to line up with its title. A title that does not fit ends in an ellipsis and
  shows in full as a tooltip on hover and keyboard focus; the detail text gives way first.
- **States.** Inside `ImGui::BeginDisabled` the headers draw in labelTertiary and do not toggle.

`BeginAccordionSection` returns true while its section is open or animating closed; call
`EndAccordionSection` only then. A section outside an accordion works on its own (no hairline, no
header keys). Status: ready.

### BeginDisclosure

```cpp
[[nodiscard]] bool BeginDisclosure(const char* label, bool* open, const DisclosureOptions& options = {});
void EndDisclosure();
class DisclosureScope;
```

An inline toggle that reveals the content below it with the same animated height as an accordion
section (clipped only while it moves, no focus inside while it closes, at once with reduced motion).

- **Styles.** `Row` (the default) is a full-width row with a chevron and the label; its content is
  indented to line up with the label. `Link` is accent text with a chevron, as wide as its content,
  underlined on hover; its content starts at the link's edge.
- **Summary.** `summary` is drawn after the label in labelSecondary while the disclosure is closed.
- **State.** `open` is the caller's flag and is written on every toggle; with a null `open` the
  state is kept under the id (`defaultOpen` the first time) and saved in the ini file.
- **Keys.** A click, Enter or Space toggles it; it is a Tab stop with the focus ring after keyboard
  input. A cut label shows in full as a tooltip on hover and keyboard focus.
- **States.** Inside `ImGui::BeginDisabled` it draws in labelTertiary and does not toggle.

Status: ready.

### BeginCard

```cpp
void BeginCard(const char* label, const CardOptions& options = {});
void EndCard();
class CardScope;
```

A grouped surface in bgSecondary with the card radius, not interactive; inside a shell it is one
step up from the shell instead: the `fill[2]` wash on glass, so the blur shows through it, and that
wash laid over the shell's surface on an opaque shell. The visible label part is a header line in
Headline with the optional `icon` before it (`"##id"` for a card without one); a title that does not
fit ends in an ellipsis and shows in full as a tooltip on hover. The content sits inside `padding`
(units; 0 for `spacing.lg`), and items that fill the available width stop at the inner edge. The
card fills the available width unless `width` is set; `height` is a minimum, the card grows with its
content. Its content is always submitted and `EndCard` is always called; after it the card is the
last item. Ids are not scoped by the card. Scroll areas inside a card fade into its surface color.
Inside `ImGui::BeginDisabled` the title draws in labelTertiary. Status: ready.

### BeginGroupBox

```cpp
[[nodiscard]] bool BeginGroupBox(const char* label, const GroupBoxOptions& options = {});
void EndGroupBox();
class GroupBoxScope;
```

A titled region that groups controls: the title in Headline with the optional `icon`, the optional
`description` under it in Footnote and labelSecondary (wrapped), then the controls inside a separator
hairline with the card radius and `spacing.md` padding. It fills the available width unless `width`
is set; items that fill the available width stop at the inner edge.

With `collapsible` the title row becomes a toggle (chevron, Enter, Space or a click; a Tab stop with
the focus ring) that opens and closes the bordered region with the animated height of the accordion,
and the open state is kept under the id (`defaultOpen` the first time) and saved in the ini file.
`BeginGroupBox` returns false while it is collapsed; call `EndGroupBox` only after true. To disable
every control in the box, wrap it in `ImGui::BeginDisabled`: the title and description then draw in
labelTertiary. After `EndGroupBox` the whole box is the last item. Status: ready.

### BeginScrollArea

```cpp
[[nodiscard]] bool BeginScrollArea(const char* id, const ScrollAreaOptions& options = {});
void EndScrollArea();
class ScrollAreaScope;
```

A scrolling region on the scroll core: a Dear ImGui child window whose overlay scrollbar is thin at
rest, wider while the pointer is over it, and dimmed (`scroll.barRestOpacity`, never hidden) a
moment after the last scroll while the pointer is elsewhere; the wheel
scrolls smoothly, and with `edgeFades` the content fades into the surface behind the area (bg, or
the card's color inside a card) where more of it continues past an edge. `horizontal` adds sideways
scrolling. The width fills the available width unless `width` is set; `height` 0 fills the available
height, a negative value leaves that many units free below the area.

While the content is taller than the area, it ends before the bar: the available width shrinks by
the bar's gutter (the `scroll` tokens `barInset`, `barThicknessHover` and `barGap`, 16 units from
the area's edge with the starting values), so nothing lies under the bar. Content that fits has the
full width. With `horizontal`, the content also stops that far above the horizontal bar.

`gutter` says when that strip is kept free:

- `ScrollGutter::WhileScrolling` (the default): while the content is taller than the area, so the
  content changes its width when the bar comes or goes. It does so in one step and no frame shows
  it at the wrong width. The frame in which the content's height crosses the area's is still laid
  out at the old width, since nothing is known of the content before it is submitted; that frame
  is not shown, the picture of the frame before stands in its place, and the next frame has the
  new width. The same holds for the frame an area lays out at the full width on trial (content
  that reflows with its width, tiles in columns or wrapped text, can fit at the full width and
  overflow beside the gutter) when the trial does not fit. An area that has just appeared has no
  frame before: where its content scrolls it is not drawn in its first frame and appears in the
  next, with the gutter. Parts that follow their place with motion (a selection pill, a slider's
  knob) ease into a changed width over the next frames, as after any resize.
- `ScrollGutter::Always`: in every frame. The content has one width whether or not it scrolls, so
  nothing reflows when the bar comes or goes and no frame is laid out on trial. For a page whose
  content fills the width and grows and shrinks past the area's height (a list of cards, a form
  with sections that open).
- `ScrollGutter::None`: never. The bar lies over the content, for a caller that keeps the strip
  clear itself.

The bar and the edge fades are drawn for the content of the frame they are drawn in: content that
grows or shrinks moves the thumb in that same frame.

Keyboard navigation crosses into the area and scrolls it to the focused item; with the focus inside,
Page Up and Page Down move it by a page and Home and End to the ends. `ImGui::SetScrollHereY` and
the other stock scroll calls work inside. The bars are mouse affordances and take no focus.
`BeginScrollArea` returns false while the area is out of sight (from its second frame on, because a
new child window lays out its items once to measure them), and then closes its child window itself;
call `EndScrollArea` only after true. The content keeps ids under the area. Status: ready.

### BeginVirtualList

```cpp
[[nodiscard]] bool BeginVirtualList(const char* id, int rowCount, ImGuiSelectionBasicStorage* selection,
                                    const VirtualListOptions& options = {});
bool VirtualListRow(int index);
void EndVirtualList();
void SetNextVirtualListScrollTo(int row);
class VirtualListScope;
```

A scrolling list of `rowCount` rows of one height with arbitrary content, on the list view of the
list core.

- **Rows.** Loop `facet::NextVisibleRows` and start each row with `VirtualListRow(index)`: a
  full-width row item (hover fill, selection fill, focus ring) that leaves the cursor on the row's
  line for the caller's content. Only the visible rows are handed out, plus the focused row and the
  range start of a Shift selection, so a frame costs the same for fifty rows or a million; the rows
  before and after are skipped with their height, so the scrollbar is right. The row height is
  `rowHeight` in units, or the list row height of the inherited control size.
- **Selection.** With `selection` set, click, Ctrl+click, Shift+click, Shift with the arrows, Ctrl+A,
  Escape and box select (a drag from empty space) write it through `ImGui::BeginMultiSelect`, keyed by
  the storage's index adapter. With a null `selection` the rows are not selectable but still take
  focus and activate.
- **Keys.** The list is one Tab stop; the arrows, Page Up and Page Down move the focus, Home and End
  go to the first and last row (exact at a million rows), and Enter or a double click activates the
  focused row: `VirtualListRow` returns true for it on that frame. Typed characters do not search,
  because the list does not know the rows' text.
- **States.** While `state` is Loading or Error, or with no rows, the area keeps its size and shows
  the loading, error (`errorText`, else `Strings::loadFailed`) or empty state (`emptyText`, else
  `Strings::empty`), and `BeginVirtualList` returns false.
- **Size.** The width is the next-item width when one was set, else the available width; `height`
  0 fills the available height. The scroll position is the scroll area's, kept under the id.
- `SetNextVirtualListScrollTo(row)` scrolls the next `BeginVirtualList` so that `row` is in view,
  once.

`BeginVirtualList` returns false while hidden, not Ready or empty; call `EndVirtualList` only after
true. When the list is the first item of a window that takes keyboard focus, Dear ImGui's
multi-select puts the first row into the selection as the focus lands on it, as in a stock list.
Status: ready.

### BeginInspectorPane

```cpp
void BeginInspectorPane(const char* label, bool* visible, const InspectorPaneOptions& options = {});
[[nodiscard]] bool InspectorPaneNext();
void EndInspectorPane();
class InspectorPaneScope;
```

A region with a details pane at its trailing edge, as wide as the next-item width or the available
width and `height` units tall (0: the available height).

- **Parts.** The main content follows `BeginInspectorPane`; `InspectorPaneNext` switches to the pane
  and returns whether its content is shown (open or sliding), false while `*visible` is false and
  on a second call. The main content and the pane are child windows that scroll on their own.
  `EndInspectorPane` is always called; after it the region is one item of its whole size.
- **Pane.** bgSecondary with a hairline along its leading edge and `spacing.lg` padding; a title row
  with the visible label part in Headline (cut with an ellipsis and a tooltip) and, when `visible`
  is not null, a close button named by `Strings::close` that writes `*visible = false`. The caller
  writes true to open it; a null `visible` keeps it open without a close button.
- **Sliding.** The pane slides in and out over `motion.durationStandard` (at once with reduced
  motion); its content keeps the full pane width and is clipped while it slides, and the main content
  takes the room it leaves.
- **Width.** `paneWidth` is the first width (0: `containers.inspectorWidth`); with `resizable` the
  band of `containers.resizeBorder` along the pane's leading edge drags it (the edge hairline takes
  the accent while the band is hovered or dragged, at the same width), within `minPaneWidth`
  (0: `containers.inspectorMinWidth`) and `maxPaneWidth` (0: half the region). The width is kept in
  units under the id and saved in the ini file.
- **Compact.** In a Compact width (`core/layout.h`) the main content keeps the whole region and the
  pane floats over it at its trailing edge as a drawer, on the elevated surface with its shadow, up
  to the region's width less spacing.xxxl, so a strip of the main content stays in view.

Moving the width by keyboard is not supported; the close button and the content are keyboard
reachable. Status: ready.

## Usage examples

An overlay menu inside a game or another host. The controller fades the menu, the shell keeps its
place and size, the mini window stays on screen while pinned, and the host routes input with the
queries:

```cpp
static bool menuVisible = true, statsPinned = false;
facet::NewFrame();
static const facet::ShortcutId toggleMenu = facet::RegisterShortcut("app.menu", ImGuiKey_Insert, {.label = "Show menu"});
if (facet::BeginOverlay("overlay", &menuVisible, {.toggleShortcut = toggleMenu}))
{
    // The shell's own flag: closing it hides the menu, and the overlay fades the shell out.
    bool shellOpen = true;
    if (facet::BeginShell("Settings###settings", &shellOpen,
                          {.minSize = {320.0f, 240.0f}, .closeOnEscape = true}))
    {
        DrawSettings();
        facet::EndShell();
    }
    if (!shellOpen)
        menuVisible = false;
    facet::EndOverlay();
}
if (facet::BeginMiniWindow("Stats", &statsPinned))
{
    DrawStats();
    facet::EndMiniWindow();
}
facet::EndFrame();
ForwardInputToHost(!facet::OverlayWantsMouse(), !facet::OverlayWantsKeyboard());
```

A borderless desktop app. Facet draws the whole window and answers the host's hit test, so the
window keeps native resizing, snapping and snap layouts:

```cpp
// Frame code
const bool maximized = IsZoomed(hwnd) != 0;
if (facet::BeginAppFrame("app", {.hostMaximized = maximized, .minSize = {640.0f, 400.0f}}))
{
    facet::BeginTitleBar("Editor", {.icon = facet::Icon("monitor"), .windowButtons = true, .maximized = maximized});
    DrawTitleBarItems();                                       // the app's trailing items
    facet::EndTitleBar();
    switch (facet::TitleBarButtonPressed())
    {
    case facet::WindowButton::Minimize: ShowWindow(hwnd, SW_MINIMIZE); break;
    case facet::WindowButton::Maximize: ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
    case facet::WindowButton::Close: PostMessage(hwnd, WM_CLOSE, 0, 0); break;
    default: break;
    }
    DrawContent();
    facet::EndAppFrame();
}

// Window procedure of the host. One call answers the hit test (HTCAPTION, the edges and corners,
// HTMAXBUTTON for the maximize button), passes a press on the maximize button to Dear ImGui, sets
// the cursor over it and fills in the size limits of BeginAppFrame:
if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
    return 1;
std::intptr_t result = 0;
if (facet::AppFrameWindowMessage(hwnd, msg, wParam, lParam, &result))
    return static_cast<LRESULT>(result);
// ... the host's own messages, then DefWindowProc ...
```

A host that keeps its window from being dragged for a while (a dialog is open) changes the answer
to the hit test before it returns it:

```cpp
if (msg == WM_NCHITTEST && dialogOpen && (result == HTCAPTION || result == HTMAXBUTTON))
    return HTCLIENT;
```

A host that answers the messages itself uses the pieces the call is made of. The hit test maps
`AppFrameHitTest` to the system's codes:

```cpp
case WM_NCHITTEST:
    switch (facet::AppFrameHitTest(ClientPoint(hwnd, lParam)))
    {
    case facet::FrameHit::Caption: return HTCAPTION;
    case facet::FrameHit::MaximizeButton: return HTMAXBUTTON;
    case facet::FrameHit::Left: return HTLEFT;
    // ... the other edges and corners ...
    default: return HTCLIENT;
    }
// Over HTMAXBUTTON the system sends non-client button messages. The Win32 backend of Dear ImGui
// already turns WM_NCMOUSEMOVE into a mouse position; the host forwards the button itself and
// keeps the message from DefWindowProc, so the drawn button shows hover and press:
case WM_NCLBUTTONDOWN:
case WM_NCLBUTTONUP:
    if (wParam == HTMAXBUTTON)
    {
        ImGui::GetIO().AddMouseButtonEvent(0, msg == WM_NCLBUTTONDOWN);
        return 0;
    }
    break;
```

The window placement keeps its position in physical pixels of the virtual screen and its size in
design units, so the window reopens at the same place and at the same apparent size on a monitor
with another scale. Dear ImGui reads the ini file in the first `ImGui::NewFrame`, so a host that
wants the placement before its window shows reads the ini file itself after `facet::Init`:

```cpp
HWND hwnd = CreateHostWindowHidden();               // not visible yet
CreateDevice(hwnd);
ImGui::CreateContext();
facet::Init(desc);
ImGui::LoadIniSettingsFromDisk(ImGui::GetIO().IniFilename);
facet::FramePlacement placement;
if (facet::LoadAppFramePlacement("main", &placement))
    ApplyPlacement(hwnd, ClampToMonitors(placement));  // size in pixels: restoredSize * the monitor's scale
ShowWindow(hwnd, placement.maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
// WM_EXITSIZEMOVE and WM_CLOSE:
facet::SaveAppFramePlacement("main", CurrentPlacement(hwnd));   // restored rect, Scale() and IsZoomed
```

A virtual list with ten thousand rows and multiple selection:

```cpp
static ImGuiSelectionBasicStorage selection;
if (facet::BeginVirtualList("log", rowCount, &selection, {.state = loadState}))
{
    facet::RowRange rows;
    while (facet::NextVisibleRows(&rows))
        for (int row = rows.first; row < rows.last; ++row)
        {
            if (facet::VirtualListRow(row))
                OpenEntry(row);
            facet::Text(facet::TextStyle::Body, "%s", EntryText(row));
        }
    facet::EndVirtualList();
}
```

An inspector pane next to the main content:

```cpp
facet::BeginInspectorPane("Details", &showDetails);
DrawDocument();
if (facet::InspectorPaneNext())
    DrawDetails(selection);
facet::EndInspectorPane();
```

## Later

No widget of this family is in the later tier.
