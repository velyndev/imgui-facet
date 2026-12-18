// Behaviour of the layout family (facet/widgets/layout.h). The core width classes and the labelled
// row layout of facet/core/layout.h are tested in tests/test_layout.cpp.
//
// One test case per behaviour of an implemented widget; docs/writing-a-widget.md describes the
// pattern. The API checks are in tests/test_api_layout.cpp.

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <facet/facet.h>

#include "internal/row_layout.h"
#include "internal/state_storage.h"
#include "widgets/layout/layout_internal.h"
#include "support/session.h"
#include "support/structure_api_check.h"

namespace
{

using namespace facet::test::structure;
namespace fi = facet::internal;

// Restores the theme a test changes.
struct ThemeGuard
{
    facet::Theme saved = facet::T();
    ~ThemeGuard() { facet::SetTheme(saved, false); }
};

// Turns animations off for the guard's lifetime, so values reach their targets at once.
struct ReducedMotion : ThemeGuard
{
    ReducedMotion()
    {
        facet::Theme theme = facet::T();
        theme.motion.reduceMotion = true;
        facet::SetTheme(theme, false);
    }
};

// Restores the UI scale a test changes.
struct ScaleGuard
{
    float saved = facet::UiScale();
    ~ScaleGuard() { facet::SetUiScale(saved); }
};

// A child region `width` pixels wide (and tall enough for a few rows) around `body`.
template <class Body>
void InRegion(const char* id, float width, Body&& body, float height = 0.0f)
{
    const float h = height > 0.0f ? height : facet::Px(facet::T().metrics.controlHeightLarge * 10.0f);
    ImGui::BeginChild(id, ImVec2(width, h));
    body();
    ImGui::EndChild();
}

} // namespace

// ---- SettingsRow --------------------------------------------------------------------------------

TEST_CASE("Settings rows put their controls at one x whatever the label lengths")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    fi::RowLayout shortRow;
    fi::RowLayout longRow;
    session.SetUi([&] {
        facet::BeginSettingsRow("A");
        ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
        session.Track("short");
        facet::EndSettingsRow();
        shortRow = fi::LastSettingsRowLayout();
        facet::BeginSettingsRow("A label much longer than the label column of every settings row");
        ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
        session.Track("long");
        facet::EndSettingsRow();
        longRow = fi::LastSettingsRowLayout();
    });
    session.Frames(2);
    CHECK_FALSE(shortRow.stacked);
    CHECK_FALSE(longRow.stacked);
    CHECK(session.ItemRect("short").Min.x == doctest::Approx(session.ItemRect("long").Min.x));
    CHECK(shortRow.control.Min.x == doctest::Approx(longRow.control.Min.x));
    // The long label is cut at its column and never reaches the control.
    CHECK(longRow.truncated);
    CHECK_FALSE(shortRow.truncated);
    CHECK(longRow.label.Max.x < longRow.control.Min.x);
    // The label column is the token: the control starts there.
    const float column = facet::Px(facet::T().layout.labelColumn);
    CHECK(session.ItemRect("short").Min.x - shortRow.label.Min.x == doctest::Approx(column).epsilon(0.01));
}

TEST_CASE("A settings row stacks its control under the label in a Compact width")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    fi::RowLayout narrow;
    fi::RowLayout wide;
    float narrowWidth = 0.0f;
    session.SetUi([&] {
        const facet::Theme& theme = facet::T();
        InRegion("narrow", facet::Px(theme.layout.labelColumn + theme.layout.minRowControl * 0.5f), [&] {
            narrowWidth = ImGui::GetContentRegionAvail().x;
            facet::BeginSettingsRow("Label", {.description = "A description under the label"});
            ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
            session.Track("narrow");
            facet::EndSettingsRow();
            narrow = fi::LastSettingsRowLayout();
        });
        InRegion("wide", facet::Px(theme.layout.regularFrom + 40.0f), [&] {
            facet::BeginSettingsRow("Label", {.description = "A description under the label"});
            ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
            session.Track("wide");
            facet::EndSettingsRow();
            wide = fi::LastSettingsRowLayout();
        });
    });
    session.Frames(2);
    CHECK(narrow.stacked);
    CHECK_FALSE(wide.stacked);
    // Stacked: the control is under the label and takes the whole width.
    CHECK(session.ItemRect("narrow").Min.y > narrow.label.Max.y);
    CHECK(session.ItemRect("narrow").GetWidth() == doctest::Approx(narrowWidth));
    // Beside: label and control share the line.
    CHECK(wide.label.Min.y < session.ItemRect("wide").Max.y);
    CHECK(wide.label.Max.y > session.ItemRect("wide").Min.y);
}

TEST_CASE("A column of settings rows stacks at one width when one row has a reset button")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    fi::RowLayout plain;
    fi::RowLayout resettable;
    session.SetUi([&] {
        const facet::Theme& theme = facet::T();
        // Wide enough for a plain row beside its label, too narrow once a reset slot is taken off.
        const float slot = facet::ControlHeight(facet::ControlSize::Regular) + facet::Px(theme.spacing.sm);
        const float width = facet::Px(theme.layout.labelColumn + theme.layout.minRowControl) + slot * 0.5f;
        InRegion("column", width, [&] {
            facet::BeginSettingsRow("Plain");
            ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
            session.Track("plain");
            facet::EndSettingsRow();
            plain = fi::LastSettingsRowLayout();
            facet::BeginSettingsRow("Resettable", {.modified = true, .resetButton = true});
            ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
            session.Track("resettable");
            facet::EndSettingsRow();
            resettable = fi::LastSettingsRowLayout();
        });
    });
    session.Frames(3);
    CHECK(resettable.stacked);
    CHECK(plain.stacked == resettable.stacked);
    CHECK(session.ItemRect("plain").Min.x == doctest::Approx(session.ItemRect("resettable").Min.x));
    CHECK(session.ItemRect("plain").Max.x == doctest::Approx(session.ItemRect("resettable").Max.x));
}

TEST_CASE("Settings rows in a card form a column apart from the rows around it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    float cardRight = 0.0f;
    session.SetUi([&] {
        facet::BeginSettingsRow("Outside", {.modified = true, .resetButton = true});
        ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
        session.Track("outside");
        facet::EndSettingsRow();
        facet::BeginCard("Card");
        cardRight = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        facet::BeginSettingsRow("Inside");
        ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
        session.Track("inside");
        facet::EndSettingsRow();
        facet::EndCard();
        // Back outside the card: a plain row keeps the reset slot of the outside column.
        facet::BeginSettingsRow("After");
        ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
        session.Track("after");
        facet::EndSettingsRow();
    });
    session.Frames(3);
    // No row of the card has a reset button, so its control reaches the card's inner edge.
    CHECK(session.ItemRect("inside").Max.x == doctest::Approx(cardRight));
    CHECK(session.ItemRect("after").Max.x == doctest::Approx(session.ItemRect("outside").Max.x));
}

TEST_CASE("A settings row lines its label up with the text of a control of any size")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const facet::ControlSize sizes[] = {facet::ControlSize::Small, facet::ControlSize::Regular, facet::ControlSize::Large};
    fi::RowLayout rows[3];
    float buttonHeight[3] = {};
    float textTop[3] = {};
    session.SetUi([&] {
        for (int i = 0; i < 3; ++i)
        {
            ImGui::PushID(i);
            facet::BeginSettingsRow("Label");
            facet::Button("Apply", {.size = sizes[i]});
            // The button's text sits where CenteredTextY puts it in the button's text style.
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 max = ImGui::GetItemRectMax();
            buttonHeight[i] = max.y - min.y;
            facet::PushTextStyle(facet::ControlTextStyle(sizes[i]));
            textTop[i] = facet::CenteredTextY(min.y, max.y - min.y);
            facet::PopTextStyle();
            facet::EndSettingsRow();
            rows[i] = fi::LastSettingsRowLayout();
            ImGui::PopID();
        }
    });
    session.Frames(3);
    for (int i = 0; i < 3; ++i)
    {
        CAPTURE(i);
        CHECK(buttonHeight[i] == doctest::Approx(facet::ControlHeight(sizes[i])));
        CHECK(rows[i].label.Min.y == doctest::Approx(textTop[i]));
    }
}

TEST_CASE("Settings rows push their label, so every control can use the same id")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    session.SetUi([&] {
        facet::BeginSettingsRow("First");
        ImGui::Button("##value");
        session.Track("first");
        facet::EndSettingsRow();
        facet::BeginSettingsRow("Second");
        ImGui::Button("##value");
        session.Track("second");
        facet::EndSettingsRow();
    });
    session.Frame();
    CHECK(session.ItemId("first") != 0);
    CHECK(session.ItemId("first") != session.ItemId("second"));
}

TEST_CASE("The reset button of a modified settings row is reported by SettingsRowResetPressed")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool modified = true;
    int resets = 0;
    fi::RowLayout layout;
    session.SetUi([&] {
        facet::BeginSettingsRow("Strength", {.modified = modified, .resetButton = true});
        ImGui::Button("##value", ImVec2(-FLT_MIN, 0.0f));
        session.Track("control");
        facet::EndSettingsRow();
        layout = fi::LastSettingsRowLayout();
        if (facet::SettingsRowResetPressed())
            ++resets;
        // A row after it without a reset button: the query answers for the last row only.
        facet::BeginSettingsRow("Other");
        facet::EndSettingsRow();
        CHECK_FALSE(facet::SettingsRowResetPressed());
    });
    session.Frames(2);
    const float gap = facet::Px(facet::T().spacing.sm);
    const float size = layout.control.GetHeight();
    const ImVec2 reset(layout.control.Max.x + gap + size * 0.5f, layout.control.Min.y + size * 0.5f);
    // The control leaves room for the button at the end of the row.
    CHECK(session.ItemRect("control").Max.x <= layout.control.Max.x + 0.5f);
    session.Click(reset);
    CHECK(resets == 1);
    // Not modified: the button is gone, the slot stays.
    modified = false;
    session.Frames(2);
    session.Click(reset);
    CHECK(resets == 1);
}

TEST_CASE("Settings rows leave every stack balanced, also nested, disabled and outside a frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    const int errorsBefore = fi::UsageErrorCount();
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::BeginSettingsRow("Outer", {.description = "Text", .icon = facet::Icon("layers"), .modified = true,
                                              .resetButton = true});
            facet::BeginSettingsRow("Inner");
            ImGui::TextUnformatted("control");
            facet::EndSettingsRow();
            facet::EndSettingsRow();
        });
        ImGui::BeginDisabled();
        CHECK_BALANCED({
            facet::SettingsRowScope row("Disabled");
            ImGui::Button("##value");
        });
        ImGui::EndDisabled();
        CHECK_BALANCED({
            facet::BeginSettingsRow(nullptr);
            facet::EndSettingsRow();
        });
    });
    session.Frames(2);
    CHECK(fi::UsageErrorCount() == errorsBefore);
    CHECK(fi::OpenScopeCount() == 0);
    // Outside a frame nothing is drawn and the scope still balances.
    facet::BeginSettingsRow("outside");
    facet::EndSettingsRow();
    CHECK(fi::OpenScopeCount() == 0);
    CHECK_FALSE(facet::SettingsRowResetPressed());
}

// ---- Stack --------------------------------------------------------------------------------------

TEST_CASE("A vertical stack puts its gap between the items and fills its width with Stretch")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const float width = 200.0f;
    session.SetUi([&] {
        facet::BeginStack("column", {.gap = facet::Gap::Loose, .align = facet::LayoutAlign::Stretch, .width = width});
        ImGui::Button("first");
        session.Track("first");
        facet::Button("second", {.width = facet::kFill});
        session.Track("second");
        ImGui::Button("third", ImVec2(-FLT_MIN, 0.0f));
        session.Track("third");
        facet::EndStack();
        session.Track("stack");
        ImGui::Button("after");
        session.Track("after");
    });
    session.Frames(2);
    const float gap = facet::Px(facet::T().spacing.lg);
    CHECK(session.ItemRect("second").Min.y - session.ItemRect("first").Max.y == doctest::Approx(gap));
    CHECK(session.ItemRect("third").Min.y - session.ItemRect("second").Max.y == doctest::Approx(gap));
    // Fields and fill-width items take the stack width, not the window's.
    CHECK(session.ItemRect("second").GetWidth() == doctest::Approx(facet::Px(width)));
    CHECK(session.ItemRect("third").GetWidth() == doctest::Approx(facet::Px(width)));
    // The stack is the last item and covers its items; the window's spacing follows it.
    const ImRect stack = session.ItemRect("stack");
    CHECK(stack.GetWidth() == doctest::Approx(facet::Px(width)));
    CHECK(stack.Max.y == doctest::Approx(session.ItemRect("third").Max.y));
    CHECK(session.ItemRect("after").Min.y - stack.Max.y == doctest::Approx(ImGui::GetStyle().ItemSpacing.y));
}

TEST_CASE("A horizontal stack lines its items up, and a spacer pushes the rest to the end")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const float width = 400.0f;
    session.SetUi([&] {
        facet::BeginStack("row", {.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center,
                                  .width = width});
        facet::Button("small", {.size = facet::ControlSize::Small});
        session.Track("small");
        facet::Button("next", {.size = facet::ControlSize::Small});
        session.Track("next");
        facet::StackSpacer();
        facet::Button("large", {.size = facet::ControlSize::Large});
        session.Track("large");
        facet::EndStack();
        session.Track("stack");
    });
    session.Frames(3);
    const ImRect smallButton = session.ItemRect("small");
    const ImRect next = session.ItemRect("next");
    const ImRect large = session.ItemRect("large");
    const ImRect stack = session.ItemRect("stack");
    const float gap = facet::Px(facet::T().spacing.sm);
    // One line, the gap between neighbours.
    CHECK(next.Min.x - smallButton.Max.x == doctest::Approx(gap));
    CHECK(next.Min.y == doctest::Approx(smallButton.Min.y));
    // The spacer takes the free space: the item after it ends at the stack's end.
    CHECK(large.Max.x == doctest::Approx(stack.Min.x + facet::Px(width)).epsilon(0.001));
    // Center: the small run sits in the middle of the line the large button sets.
    CHECK(stack.GetHeight() == doctest::Approx(large.GetHeight()));
    CHECK((smallButton.Min.y + smallButton.Max.y) * 0.5f == doctest::Approx((large.Min.y + large.Max.y) * 0.5f).epsilon(0.01));
}

TEST_CASE("A horizontal stack that fits its items reports its own size and restores the layout")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    session.SetUi([&] {
        facet::BeginStack("row", {.orientation = facet::Orientation::Horizontal, .gap = facet::Gap::None});
        ImGui::Button("a", ImVec2(40.0f, 20.0f));
        session.Track("a");
        ImGui::Button("b", ImVec2(30.0f, 20.0f));
        session.Track("b");
        facet::EndStack();
        session.Track("stack");
        ImGui::Button("below");
        session.Track("below");
    });
    session.Frames(2);
    CHECK(session.ItemRect("b").Min.x == doctest::Approx(session.ItemRect("a").Max.x));
    CHECK(session.ItemRect("stack").GetWidth() == doctest::Approx(70.0f));
    // The window's own layout is vertical again after the stack.
    CHECK(session.ItemRect("below").Min.y > session.ItemRect("stack").Max.y);
    CHECK(session.ItemRect("below").Min.x == doctest::Approx(session.ItemRect("stack").Min.x));
}

TEST_CASE("A horizontal stack in a settings row puts several controls side by side at their own widths")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool on = true;
    bool alone = false;
    ImVec4 color(0.25f, 0.5f, 1.0f, 1.0f);
    ImRect slot;
    session.SetUi([&] {
        // One control fills the slot's width, as before: the row pushes it.
        facet::BeginSettingsRow("Alone");
        facet::Toggle("##on", &alone);
        session.Track("alone");
        facet::EndSettingsRow();

        facet::BeginSettingsRow("Several");
        facet::BeginStack("##controls", {.orientation = facet::Orientation::Horizontal});
        facet::Toggle("##on", &on);
        session.Track("toggle");
        facet::ColorWell("##color", &color);
        session.Track("color");
        facet::IconButton("More options", facet::Icon("settings"));
        session.Track("more");
        // A width pushed inside the stack is for its items.
        ImGui::PushItemWidth(123.0f);
        facet::Button("Wide");
        session.Track("pushed");
        ImGui::PopItemWidth();
        facet::EndStack();
        facet::EndSettingsRow();
        slot = facet::internal::LastSettingsRowLayout().control;

        // After the stack the row's own width applies again.
        facet::BeginSettingsRow("After");
        facet::Button("Fill");
        session.Track("after");
        facet::EndSettingsRow();
    });
    session.Frames(3);
    const ImRect toggle = session.ItemRect("toggle");
    const ImRect well = session.ItemRect("color");
    const ImRect more = session.ItemRect("more");
    const ImRect pushed = session.ItemRect("pushed");
    const float gap = facet::Px(facet::T().spacing.sm);
    REQUIRE(slot.GetWidth() > 300.0f);
    CHECK(session.ItemRect("alone").GetWidth() == doctest::Approx(slot.GetWidth()));
    // Each control is as wide as its own content, not as the slot.
    CHECK(toggle.GetWidth() < 80.0f);
    CHECK(well.GetWidth() < 80.0f);
    CHECK(more.GetWidth() == doctest::Approx(more.GetHeight()));
    // They start at the slot, follow one another a gap apart on one line, and stay inside it.
    CHECK(toggle.Min.x == doctest::Approx(slot.Min.x));
    CHECK(well.Min.x - toggle.Max.x == doctest::Approx(gap));
    CHECK(more.Min.x - well.Max.x == doctest::Approx(gap));
    CHECK(well.GetCenter().y == doctest::Approx(toggle.GetCenter().y));
    CHECK(more.GetCenter().y == doctest::Approx(toggle.GetCenter().y));
    CHECK(pushed.Max.x <= slot.Max.x + 0.5f);
    CHECK(pushed.GetWidth() == doctest::Approx(123.0f));
    CHECK(session.ItemRect("after").GetWidth() == doctest::Approx(slot.GetWidth()));
}

TEST_CASE("An aligned settings row draws its controls only once their place is measured")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    std::vector<bool> visible;
    std::vector<float> left;
    session.SetUi([&] {
        facet::BeginSettingsRow("Row", {.controlAlign = facet::Align::End});
        ImGui::Button("b", ImVec2(30.0f, 20.0f));
        visible.push_back(ImGui::IsItemVisible());
        left.push_back(ImGui::GetItemRectMin().x);
        facet::EndSettingsRow();
    });
    session.Frames(3);
    REQUIRE(visible.size() >= 3);
    // The first frame lays the control out at the start of the slot without drawing it; from the
    // second on it is drawn, at its place at the end, which no longer changes.
    CHECK_FALSE(visible[0]);
    CHECK(visible[1]);
    CHECK(visible[2]);
    CHECK(left[1] > left[0]);
    CHECK(left[2] == doctest::Approx(left[1]));
}

TEST_CASE("controlAlign puts compact controls at the end or the middle of the slot and lets a field fill it")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool on = false;
    bool more = true;
    ImVec4 color(0.25f, 0.5f, 1.0f, 1.0f);
    float value = 0.5f;
    ImRect endSlot;
    ImRect pairSlot;
    ImRect fieldSlot;
    ImRect centerSlot;
    session.SetUi([&] {
        facet::BeginSettingsRow("Switch", {.controlAlign = facet::Align::End});
        facet::Toggle("##on", &on);
        session.Track("switch");
        facet::EndSettingsRow();
        endSlot = fi::LastSettingsRowLayout().control;

        facet::BeginSettingsRow("Pair", {.controlAlign = facet::Align::End});
        facet::ColorWell("##color", &color);
        session.Track("well");
        facet::Toggle("##on", &more);
        session.Track("pair switch");
        facet::EndSettingsRow();
        pairSlot = fi::LastSettingsRowLayout().control;

        facet::BeginSettingsRow("Field", {.controlAlign = facet::Align::End});
        facet::Slider("##value", &value, 0.0f, 1.0f);
        session.Track("field");
        facet::EndSettingsRow();
        fieldSlot = fi::LastSettingsRowLayout().control;

        facet::BeginSettingsRow("Centered", {.controlAlign = facet::Align::Center});
        facet::Toggle("##on", &on);
        session.Track("centered");
        facet::EndSettingsRow();
        centerSlot = fi::LastSettingsRowLayout().control;

        // The next row is unaligned again and its control fills the slot.
        facet::BeginSettingsRow("After");
        facet::Button("Fill");
        session.Track("after");
        facet::EndSettingsRow();
    });
    session.Frames(3);
    REQUIRE(endSlot.GetWidth() > 300.0f);
    const ImRect sw = session.ItemRect("switch");
    CHECK(sw.GetWidth() < 80.0f);
    CHECK(std::fabs(sw.Max.x - endSlot.Max.x) <= 1.0f);
    // Several controls keep their order and gap; the last one ends the slot.
    const ImRect well = session.ItemRect("well");
    const ImRect pair = session.ItemRect("pair switch");
    CHECK(std::fabs(pair.Max.x - pairSlot.Max.x) <= 1.0f);
    CHECK(pair.Min.x - well.Max.x == doctest::Approx(facet::Px(facet::T().spacing.sm)));
    CHECK(well.GetCenter().y == doctest::Approx(pair.GetCenter().y));
    // A field takes the slot's free width, so it still spans the slot.
    const ImRect field = session.ItemRect("field");
    CHECK(std::fabs(field.Min.x - fieldSlot.Min.x) <= 1.0f);
    CHECK(std::fabs(field.Max.x - fieldSlot.Max.x) <= 1.0f);
    const ImRect centered = session.ItemRect("centered");
    CHECK(std::fabs(centered.GetCenter().x - centerSlot.GetCenter().x) <= 1.0f);
    CHECK(session.ItemRect("after").GetWidth() == doctest::Approx(endSlot.GetWidth()));
}

TEST_CASE("Every kind of control stands between a switch and a button in one row without leaving the row")
{
    facet::test::SessionOptions display;
    display.displaySize = ImVec2(900.0f, 2600.0f);
    facet::test::Session session(display);
    REQUIRE(session.Ready());
    static const char* const kChoices[] = {"First", "Second", "Third"};
    static const facet::UnitItem kUnits[] = {{"ms", 0.001}, {"s", 1.0}};
    bool on = true;
    bool check = false;
    bool checks[3] = {true, false, false};
    int choice = 0;
    int number = 5;
    int rating = 3;
    int unit = 1;
    float amount = 0.5f;
    float low = 0.2f;
    float high = 0.8f;
    float angle = 0.0f;
    double seconds = 90.0;
    double unitValue = 1.0;
    std::uint32_t hex = 0xABCDEF;
    std::string text;
    std::string path;
    ImVec4 color(0.25f, 0.5f, 1.0f, 1.0f);
    ImVec2 vector(1.0f, 2.0f);
    ImVec2 size(1920.0f, 1080.0f);
    facet::Keybind bind;
    facet::BindMode mode{};
    facet::Date date;
    date.year = 2026;
    facet::TimeOfDay time;
    facet::Icon icon;

    struct Case
    {
        const char* name;
        std::function<void()> submit;
    };
    const std::vector<Case> cases = {
        {"Checkbox", [&] { facet::Checkbox("##w", &check); }},
        {"ColorWell", [&] { facet::ColorWell("##w", &color); }},
        {"ColorWell with hex", [&] { facet::ColorWell("##w", &color, {.showHex = true}); }},
        {"Button", [&] { facet::Button("Press"); }},
        {"IconButton", [&] { facet::IconButton("Details", facet::Icon("info")); }},
        {"CopyButton", [&] { facet::CopyButton("Copy", "placeholder"); }},
        {"Link", [&] { facet::Link("Open"); }},
        {"SegmentedControl", [&] { facet::SegmentedControl("##w", &choice, kChoices); }},
        {"CycleSelector", [&] { facet::CycleSelector("##w", &choice, kChoices); }},
        {"KeybindModeSelector", [&] { facet::KeybindModeSelector("##w", &mode); }},
        {"Chip", [&] { facet::Chip("Chip"); }},
        {"Rating", [&] { facet::Rating("##w", &rating); }},
        {"Badge", [&] { facet::Badge("New"); }},
        {"StatusPill", [&] { facet::StatusPill("Online"); }},
        {"KeyCap", [&] { facet::KeyCap(ImGuiMod_Ctrl | ImGuiKey_K); }},
        {"Spinner", [&] { facet::Spinner("Loading"); }},
        {"AnglePicker", [&] { facet::AnglePicker("##w", &angle); }},
        {"Knob", [&] { facet::Knob("##w", &amount, 0.0f, 1.0f); }},
        {"KeybindCapture", [&] { facet::KeybindCapture("##w", &bind); }},
        {"Dropdown", [&] { facet::Dropdown("##w", &choice, kChoices); }},
        {"MultiDropdown", [&] { facet::MultiDropdown("##w", checks, kChoices); }},
        {"Slider", [&] { facet::Slider("##w", &amount, 0.0f, 1.0f); }},
        {"RangeSlider", [&] { facet::RangeSlider("##w", &low, &high, 0.0f, 1.0f); }},
        {"SliderWithInput", [&] { facet::SliderWithInput("##w", &amount, 0.0f, 1.0f); }},
        {"NumberInput", [&] { facet::NumberInput("##w", &number); }},
        {"DragNumber", [&] { facet::DragNumber("##w", &amount); }},
        {"TextField", [&] { facet::TextField("##w", &text); }},
        {"SearchField", [&] { facet::SearchField("##w", &text); }},
        {"SecureField", [&] { facet::SecureField("##w", &text); }},
        {"Autocomplete", [&] { facet::Autocomplete("##w", &text, kChoices); }},
        {"HexInput", [&] { facet::HexInput("##w", &hex); }},
        {"DurationInput", [&] { facet::DurationInput("##w", &seconds); }},
        {"UnitInput", [&] { facet::UnitInput("##w", &unitValue, &unit, kUnits); }},
        {"VectorInput", [&] { facet::VectorInput("##w", &vector); }},
        {"SizeInput", [&] { facet::SizeInput("##w", &size); }},
        {"PathField", [&] { facet::PathField("##w", &path); }},
        {"DatePicker", [&] { facet::DatePicker("##w", &date); }},
        {"TimePicker", [&] { facet::TimePicker("##w", &time); }},
        {"IconPicker", [&] { facet::IconPicker("##w", &icon); }},
        {"ProgressBar", [&] { facet::ProgressBar("##w", 0.4f); }},
    };
    std::vector<ImRect> slots(cases.size());
    session.SetUi([&] {
        for (std::size_t i = 0; i < cases.size(); ++i)
        {
            const std::string name = cases[i].name;
            facet::BeginSettingsRow(cases[i].name);
            facet::BeginStack("##controls", {.orientation = facet::Orientation::Horizontal});
            facet::Toggle("##on", &on);
            session.Track(name + ".switch");
            cases[i].submit();
            session.Track(name + ".control");
            facet::IconButton("More options", facet::Icon("settings"));
            session.Track(name + ".more");
            facet::EndStack();
            facet::EndSettingsRow();
            slots[i] = facet::internal::LastSettingsRowLayout().control;
        }
    });
    session.Frames(4);
    const float gap = facet::Px(facet::T().spacing.sm);
    for (std::size_t i = 0; i < cases.size(); ++i)
    {
        const std::string name = cases[i].name;
        CAPTURE(name);
        const ImRect toggle = session.ItemRect(name + ".switch");
        const ImRect control = session.ItemRect(name + ".control");
        const ImRect more = session.ItemRect(name + ".more");
        // One after the other, a gap apart, and nothing past the end of the row's control slot.
        CHECK(std::fabs(control.Min.x - (toggle.Max.x + gap)) <= 1.0f);
        CHECK(std::fabs(more.Min.x - (control.Max.x + gap)) <= 1.0f);
        CHECK(more.Max.x <= slots[i].Max.x + 0.5f);
        CHECK(control.GetWidth() >= 16.0f);
        // The switch and the button share the line; the control is centered on it, or starts at
        // its top when it is taller than a control.
        CHECK(std::fabs(more.GetCenter().y - toggle.GetCenter().y) <= 1.0f);
        const bool centered = std::fabs(control.GetCenter().y - toggle.GetCenter().y) <= 1.0f;
        const bool fromTop = std::fabs(control.Min.y - toggle.Min.y) <= 1.0f;
        CHECK((centered || fromTop));
    }
}

TEST_CASE("In a row, a segmented control keeps its labels whole and a link stands on the text line")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    static const char* const kChoices[] = {"First", "A longer second", "Third"};
    static const char* const kFirst[] = {"First"};
    bool on = true;
    int choice = 0;
    int single = 0;
    float alone = 0.0f;
    float firstWidth = 0.0f;
    session.SetUi([&] {
        // The same control on a line of its own, at the width of its content, and its first
        // segment by itself.
        facet::SegmentedControl("##alone", &single, kChoices);
        alone = ImGui::GetItemRectSize().x;
        facet::SegmentedControl("##first", &single, kFirst);
        firstWidth = ImGui::GetItemRectSize().x;

        facet::BeginSettingsRow("Several");
        facet::BeginStack("##controls", {.orientation = facet::Orientation::Horizontal});
        facet::Toggle("##on", &on);
        session.Track("switch");
        facet::SegmentedControl("##choice", &choice, kChoices);
        session.Track("segments");
        facet::Button("Press");
        session.Track("button");
        facet::Link("Open");
        session.Track("link");
        facet::EndStack();
        facet::EndSettingsRow();
    });
    session.Frames(3);
    // The link's text sits on the line of the button's text: both are centered on the control.
    const ImRect button = session.ItemRect("button");
    const ImRect link = session.ItemRect("link");
    CHECK(std::fabs(link.GetCenter().y - button.GetCenter().y) <= 1.0f);
    // The segments are as wide as their labels need, as outside a row, not equal shares of the
    // control: a click right after the short first segment lands on the long second one.
    const ImRect segments = session.ItemRect("segments");
    CHECK(segments.GetWidth() == doctest::Approx(alone));
    const float equalShare = segments.GetWidth() / 3.0f;
    REQUIRE(firstWidth < equalShare - 8.0f);
    session.Click(ImVec2(segments.Min.x + (firstWidth + equalShare) * 0.5f, segments.GetCenter().y));
    CHECK(choice == 1);
}

TEST_CASE("Controls of different heights are centered on one line when spacers separate them")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool on = true;
    float amount = 0.5f;
    session.SetUi([&] {
        facet::BeginSettingsRow("Dial");
        facet::BeginStack("##controls", {.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center});
        facet::Toggle("##on", &on);
        session.Track("switch");
        facet::StackSpacer();
        facet::Knob("##amount", &amount, 0.0f, 1.0f);
        session.Track("knob");
        facet::StackSpacer();
        facet::IconButton("More options", facet::Icon("settings"));
        session.Track("more");
        facet::EndStack();
        facet::EndSettingsRow();
    });
    session.Frames(3);
    const ImRect toggle = session.ItemRect("switch");
    const ImRect knob = session.ItemRect("knob");
    const ImRect more = session.ItemRect("more");
    const float gap = facet::Px(facet::T().spacing.sm);
    REQUIRE(knob.GetHeight() > toggle.GetHeight() + 8.0f);
    CHECK(std::fabs(toggle.GetCenter().y - knob.GetCenter().y) <= 1.0f);
    CHECK(std::fabs(more.GetCenter().y - knob.GetCenter().y) <= 1.0f);
    // Without a set width a spacer takes no room: the controls stay one gap apart.
    CHECK(std::fabs(knob.Min.x - (toggle.Max.x + gap)) <= 1.0f);
    CHECK(std::fabs(more.Min.x - (knob.Max.x + gap)) <= 1.0f);
}

TEST_CASE("The fields of a row share what its other controls leave, and the row ends where its slot ends")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    static const char* const kChoices[] = {"First", "Second", "Third"};
    bool on = true;
    int choice = 0;
    float amount = 0.5f;
    ImRect slot;
    session.SetUi([&] {
        facet::BeginSettingsRow("Shared");
        facet::BeginStack("##controls", {.orientation = facet::Orientation::Horizontal});
        facet::Toggle("##on", &on);
        session.Track("switch");
        facet::Dropdown("##choice", &choice, kChoices);
        session.Track("dropdown");
        facet::Slider("##amount", &amount, 0.0f, 1.0f);
        session.Track("slider");
        facet::IconButton("More options", facet::Icon("settings"));
        session.Track("more");
        facet::EndStack();
        facet::EndSettingsRow();
        slot = facet::internal::LastSettingsRowLayout().control;

        // A field with a width of its own keeps it, and the other field takes the rest.
        facet::BeginSettingsRow("One set");
        facet::BeginStack("##controls", {.orientation = facet::Orientation::Horizontal});
        facet::Dropdown("##choice", &choice, kChoices, {.width = 120.0f});
        session.Track("set");
        facet::Slider("##amount", &amount, 0.0f, 1.0f);
        session.Track("rest");
        facet::EndStack();
        facet::EndSettingsRow();
    });
    session.Frames(4);
    const float gap = facet::Px(facet::T().spacing.sm);
    const ImRect dropdown = session.ItemRect("dropdown");
    const ImRect slider = session.ItemRect("slider");
    const ImRect more = session.ItemRect("more");
    CHECK(std::fabs(dropdown.GetWidth() - slider.GetWidth()) <= 1.0f);
    CHECK(dropdown.GetWidth() > 100.0f);
    CHECK(std::fabs(more.Max.x - slot.Max.x) <= 2.0f);
    CHECK(std::fabs(slider.Min.x - (dropdown.Max.x + gap)) <= 1.0f);
    CHECK(session.ItemRect("set").GetWidth() == doctest::Approx(120.0f));
    CHECK(std::fabs(session.ItemRect("rest").Max.x - slot.Max.x) <= 2.0f);
}

// --- Stacks, frame by frame ---------------------------------------------------------------------
//
// A stack places its runs from the sizes of this frame, so the frames right after a change draw
// the settled picture: Session::FirstUnsettledFrame is -1.

namespace
{

// Stacks whose layout depends on the sizes of their items: buttons centered between two spacers,
// a centered row with a set height, items of different heights centered one by one, a centered
// column, and a button after them, which moves when a stack reports another size.
struct StackSamples
{
    bool show = false;
    int generation = 0;      // pushed as an id: another number is another set of stacks
    const char* first = "Back";
    int buttons = 2;
    float width = 500.0f;    // of the stacks with a set width, in pixels at scale 1

    void Ui(facet::test::Session& session)
    {
        if (!show)
            return;
        ImGui::PushID(generation);
        facet::BeginStack("centered", {.orientation = facet::Orientation::Horizontal, .width = width});
        facet::StackSpacer();
        facet::Button(first);
        session.Track("first");
        for (int i = 1; i < buttons; ++i)
        {
            ImGui::PushID(i);
            facet::Button("Next");
            ImGui::PopID();
        }
        session.Track("last");
        facet::StackSpacer();
        facet::EndStack();
        session.Track("centered");

        facet::BeginStack("tall", {.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center,
                                   .height = 80.0f});
        facet::Button("In the middle");
        session.Track("middle");
        facet::EndStack();
        session.Track("tall");

        facet::BeginStack("mixed", {.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center});
        facet::Button("Large", {.size = facet::ControlSize::Large});
        session.Track("large");
        facet::StackBreak();
        facet::Button("Small", {.size = facet::ControlSize::Small});
        session.Track("small");
        facet::StackBreak();
        facet::Text(facet::TextStyle::Body, "Text");
        session.Track("text");
        facet::EndStack();

        facet::BeginStack("column", {.align = facet::LayoutAlign::Center, .width = width});
        facet::Button("Wide button in a column");
        facet::StackBreak();
        facet::Button("Short");
        session.Track("short");
        facet::EndStack();
        session.Track("column");

        facet::Button("After the stacks");
        ImGui::PopID();
    }
};

} // namespace

TEST_CASE("A stack stands in its place in its first frame, under a new id and after its content changes")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    StackSamples ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);

    // New: the first frame is the settled one.
    ui.show = true;
    CHECK(session.FirstUnsettledFrame() == -1);
    // The layout it settled in: the buttons in the middle of the stack, the row's button in the
    // middle of its height, every item of the mixed row centered on the row, the column's items
    // centered across it.
    const ImRect centered = session.ItemRect("centered");
    const float left = session.ItemRect("first").Min.x - centered.Min.x;
    const float right = centered.Max.x - session.ItemRect("last").Max.x;
    CHECK(std::fabs(left - right) <= 1.0f);
    CHECK(left > 100.0f);
    CHECK(std::fabs(session.ItemRect("middle").GetCenter().y - session.ItemRect("tall").GetCenter().y) <= 1.0f);
    const float row = session.ItemRect("large").GetCenter().y;
    CHECK(std::fabs(session.ItemRect("small").GetCenter().y - row) <= 1.0f);
    CHECK(std::fabs(session.ItemRect("text").GetCenter().y - row) <= 1.0f);
    CHECK(std::fabs(session.ItemRect("short").GetCenter().x - session.ItemRect("column").GetCenter().x) <= 1.0f);
    // A break takes no room: the items of the mixed row stand one gap apart.
    const float gap = facet::Px(facet::T().spacing.sm);
    CHECK(std::fabs(session.ItemRect("small").Min.x - (session.ItemRect("large").Max.x + gap)) <= 1.0f);

    // Under a new id nothing is known about the stacks either.
    ui.generation = 1;
    CHECK(session.FirstUnsettledFrame() == -1);

    // Another label, another number of buttons: the runs have other sizes than a frame ago.
    ui.first = "A much longer label than before";
    CHECK(session.FirstUnsettledFrame() == -1);
    ui.buttons = 4;
    CHECK(session.FirstUnsettledFrame() == -1);
    ui.buttons = 1;
    ui.first = "Ok";
    CHECK(session.FirstUnsettledFrame() == -1);

    // Another width: the spacers take another share.
    ui.width = 320.0f;
    CHECK(session.FirstUnsettledFrame() == -1);
    ui.width = 640.0f;
    CHECK(session.FirstUnsettledFrame() == -1);
}

TEST_CASE("A field that ends its row is right in the first frame; a row that came out wrong is not drawn in it")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    static const char* const kChoices[] = {"First", "Second", "Third"};
    bool show = false;
    bool on = true;
    int choice = 0;
    std::string text = "Placeholder account name";
    const char* label = "Name";
    const char* trailing = "More";
    session.SetUi([&] {
        if (!show)
            return;
        // The field comes last: its width needs nothing from the frame before.
        facet::BeginStack("last", {.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center});
        facet::Button(label);
        facet::TextField("##name", &text);
        session.Track("field");
        facet::EndStack();
        session.Track("last");

        // A button follows the field: what it takes is known from the frame before only.
        facet::BeginStack("followed", {.orientation = facet::Orientation::Horizontal});
        facet::Toggle("##on", &on);
        facet::Dropdown("##choice", &choice, kChoices);
        facet::Button(trailing);
        session.Track("more");
        facet::EndStack();
        session.Track("followed");
    });
    session.Frames(2);

    show = true;
    session.Frame();
    const ImRect lastRow = session.ItemRect("last");
    const std::uint64_t lastRowFirst = session.FrameHash(lastRow);
    const ImRect followedRow = session.ItemRect("followed");
    // First frame: the row that ends with its field is drawn, to the end of the row; the other
    // row shows nothing.
    CHECK(session.DrawnVertices(lastRow) > 0);
    CHECK(std::fabs(session.ItemRect("field").Max.x - lastRow.Max.x) <= 1.0f);
    CHECK(session.DrawnVertices(ImRect(followedRow.Min, ImVec2(4000.0f, followedRow.Max.y))) == 0);
    // From the second frame on both stand complete, and nothing moves any more.
    CHECK(session.FirstUnsettledFrame() == -1);
    CHECK(session.DrawnVertices(session.ItemRect("followed")) > 0);
    CHECK(std::fabs(session.ItemRect("more").Max.x - session.ItemRect("followed").Max.x) <= 1.0f);
    // The first row drew the same in its first frame as it does settled.
    CHECK(session.FrameHash(session.ItemRect("last")) == lastRowFirst);

    // What stands before a field changes: the field follows in the same frame.
    label = "A longer label in front of the field";
    CHECK(session.FirstUnsettledFrame() == -1);
    label = "Id";
    CHECK(session.FirstUnsettledFrame() == -1);

    // What stands after a field changes: the field took the room of the frame before, so that
    // frame is not shown. The picture of the frame before stands in its place, and the next frame
    // is the settled one.
    for (const char* next : {"A longer label after the field", "Go"})
    {
        CAPTURE(std::string(next));
        const std::uint64_t before = session.FrameHash();
        trailing = next;
        session.Frame();
        CHECK(session.FrameHash() == before);
        CHECK(session.FirstUnsettledFrame() == -1);
        CHECK(session.FrameHash() != before);
        CHECK(std::fabs(session.ItemRect("more").Max.x - session.ItemRect("followed").Max.x) <= 1.0f);
    }
}

TEST_CASE("A run with a child window stands in its place in the frame the stack appears or changes")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool show = false;
    const char* label = "Before";
    session.SetUi([&] {
        if (!show)
            return;
        // The child window is drawn where the sizes of the last frame put its run; the stack moves
        // what it drew, with the run, to where the sizes of this frame put it.
        facet::BeginStack("row", {.orientation = facet::Orientation::Horizontal, .align = facet::LayoutAlign::Center,
                                  .width = 500.0f});
        facet::Button(label);
        facet::StackSpacer();
        ImGui::BeginChild("box", ImVec2(120.0f, 60.0f));
        ImGui::Button("Inside", ImVec2(100.0f, 30.0f));
        ImGui::BeginChild("nested", ImVec2(100.0f, 20.0f));
        ImGui::TextUnformatted("Nested");
        ImGui::EndChild();
        ImGui::EndChild();
        session.Track("box");
        facet::EndStack();
        session.Track("row");
    });
    session.Frames(2);

    // New: the first frame is the settled one, the box at the end of the row.
    show = true;
    CHECK(session.FirstUnsettledFrame() == -1);
    const ImRect row = session.ItemRect("row");
    CHECK(std::fabs(session.ItemRect("box").Max.x - row.Max.x) <= 1.0f);
    CHECK(session.DrawnVertices(session.ItemRect("box")) > 0);

    // What stands before the box changes its size: again no frame differs from the settled one.
    label = "A longer label before the box";
    CHECK(session.FirstUnsettledFrame() == -1);
    label = "Ok";
    CHECK(session.FirstUnsettledFrame() == -1);
}

TEST_CASE("A new stack does not draw a run it cannot move before the run is placed")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool show = false;
    const char* label = "Before";
    session.SetUi([&] {
        if (!show)
            return;
        // A run that leaves a channel split of the draw list open cannot be moved after it is drawn.
        facet::BeginStack("row", {.orientation = facet::Orientation::Horizontal, .width = 500.0f});
        facet::Button(label);
        facet::StackSpacer();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->ChannelsSplit(2);
        drawList->ChannelsSetCurrent(1);
        ImGui::Button("Late", ImVec2(100.0f, 30.0f));
        session.Track("late");
        facet::EndStack();
        drawList->ChannelsMerge();
        session.Track("row");
    });
    session.Frames(2);

    // New: the button was laid out right after the first one, where it does not stay. It is not
    // drawn there; the first button, which could be placed, is.
    show = true;
    session.Frame();
    const ImRect row = session.ItemRect("row");
    const ImRect misplaced = session.ItemRect("late");
    CHECK(misplaced.Max.x < row.Max.x - 100.0f);
    CHECK(session.DrawnVertices(misplaced) == 0);
    CHECK(session.DrawnVertices(row) > 0);
    // From the next frame on it stands at the end of the row, drawn, and nothing moves.
    CHECK(session.FirstUnsettledFrame() == -1);
    CHECK(std::fabs(session.ItemRect("late").Max.x - row.Max.x) <= 1.0f);
    CHECK(session.DrawnVertices(session.ItemRect("late")) > 0);

    // The stack is on screen now. What stands before the button changes: the button stays drawn,
    // at its place of the frame before for that one frame.
    label = "A longer label before it";
    session.Frame();
    CHECK(session.DrawnVertices(session.ItemRect("late")) > 0);
    CHECK(session.FirstUnsettledFrame() == -1);
}

TEST_CASE("Stacks nest, leave every stack balanced and report a stray spacer")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    int reported = 0;
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::BeginStack("outer", {.orientation = facet::Orientation::Horizontal});
            facet::BeginStack("inner", {.width = 80.0f});
            ImGui::TextUnformatted("one");
            ImGui::TextUnformatted("two");
            facet::EndStack();
            facet::StackSpacer();
            ImGui::TextUnformatted("three");
            facet::EndStack();
        });
        ImGui::BeginDisabled();
        CHECK_BALANCED({
            facet::StackScope stack("disabled", {.gap = facet::Gap::Section});
            ImGui::Button("inside");
        });
        ImGui::EndDisabled();
        CHECK_BALANCED({
            facet::BeginStack("empty");
            facet::EndStack();
        });
        const int before = fi::UsageErrorCount();
        facet::StackSpacer();
        reported = fi::UsageErrorCount() - before;
    });
    session.Frames(2);
    CHECK(reported == 1);
    CHECK(fi::OpenScopeCount() == 0);
}

// ---- Grid ---------------------------------------------------------------------------------------

TEST_CASE("A grid fits as many columns of the minimum width as it can and fills them")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    float width = 600.0f;
    ImRect cells[5];
    session.SetUi([&] {
        facet::BeginGrid("grid", {.minCellWidth = 128.0f, .width = width});
        for (int i = 0; i < 5; ++i)
        {
            facet::GridNext();
            ImGui::Button("##cell", ImVec2(-FLT_MIN, 20.0f + 10.0f * static_cast<float>(i)));
            cells[i] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        }
        facet::EndGrid();
        session.Track("grid");
    });
    session.Frames(2);
    const float gap = facet::Px(facet::T().spacing.sm);
    // (600 + 8) / (128 + 8): four columns.
    const float cell = std::floor((facet::Px(width) - gap * 3.0f) / 4.0f);
    CHECK(cells[0].GetWidth() == doctest::Approx(cell));
    CHECK(cells[1].Min.x - cells[0].Max.x == doctest::Approx(gap));
    CHECK(cells[3].Min.y == doctest::Approx(cells[0].Min.y));
    // The fifth cell starts the next row under the tallest cell of the first.
    CHECK(cells[4].Min.x == doctest::Approx(cells[0].Min.x));
    CHECK(cells[4].Min.y == doctest::Approx(cells[3].Max.y + gap));
    CHECK(session.ItemRect("grid").Max.y == doctest::Approx(cells[4].Max.y));
    // Narrower: fewer, wider columns.
    width = 300.0f;
    session.Frames(2);
    CHECK(cells[1].Min.y == doctest::Approx(cells[0].Min.y));
    CHECK(cells[2].Min.y > cells[0].Max.y);
}

TEST_CASE("A grid cell spans columns and moves to the next row when the span does not fit")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImRect cells[4];
    session.SetUi([&] {
        facet::BeginGrid("grid", {.minCellWidth = 100.0f, .maxColumns = 3, .width = 500.0f});
        const int spans[] = {2, 2, 1, 9};
        for (int i = 0; i < 4; ++i)
        {
            facet::GridNext({.columnSpan = spans[i]});
            ImGui::Button("##cell", ImVec2(-FLT_MIN, 20.0f));
            cells[i] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        }
        facet::EndGrid();
    });
    session.Frames(2);
    const float gap = facet::Px(facet::T().spacing.sm);
    const float cell = std::floor((facet::Px(500.0f) - gap * 2.0f) / 3.0f);
    CHECK(cells[0].GetWidth() == doctest::Approx(cell * 2.0f + gap));
    // Two columns do not fit after the first span: the second starts a row.
    CHECK(cells[1].Min.y > cells[0].Max.y);
    CHECK(cells[2].Min.y == doctest::Approx(cells[1].Min.y));
    // A span past the column count is clamped to it.
    CHECK(cells[3].GetWidth() == doctest::Approx(cell * 3.0f + gap * 2.0f));
}

TEST_CASE("A grid holds at a width of a few pixels, with no cell and with one, at every scale")
{
    ScaleGuard scale;
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    ImRect cells[3];
    int count = 3;
    float width = 3.0f;
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::BeginGrid("grid", {.width = width});
            for (int i = 0; i < count; ++i)
            {
                facet::GridNext();
                ImGui::Button("##cell", ImVec2(-FLT_MIN, 10.0f));
                cells[i] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            }
            facet::EndGrid();
            session.Track("grid");
        });
    });
    for (const float uiScale : {0.75f, 1.0f, 2.0f})
    {
        CAPTURE(uiScale);
        facet::SetUiScale(uiScale);
        width = 3.0f;
        count = 3;
        session.Frames(2);
        // One column, one cell per row, none overlapping.
        CHECK(cells[0].GetWidth() >= 1.0f);
        CHECK(cells[1].Min.y > cells[0].Max.y);
        CHECK(cells[2].Min.y > cells[1].Max.y);
        CHECK(cells[0].Min.x == doctest::Approx(cells[1].Min.x));
        count = 1;
        session.Frames(1);
        CHECK(session.ItemRect("grid").GetHeight() == doctest::Approx(10.0f));
        count = 0;
        session.Frames(1);
        CHECK(session.ItemRect("grid").GetHeight() == doctest::Approx(0.0f));
        // The column count follows the width in units: two minimum cells fit at every scale.
        width = facet::T().layout.minRowControl * 2.0f + facet::T().spacing.sm * 1.5f;
        count = 2;
        session.Frames(1);
        CHECK(cells[1].Min.y == doctest::Approx(cells[0].Min.y));
    }
}

TEST_CASE("A stray GridNext is reported and grids nest in their cells")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    int reported = 0;
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::GridScope grid("outer", {.maxColumns = 2});
            facet::GridNext();
            {
                facet::GridScope inner("inner", {.minCellWidth = 40.0f});
                facet::GridNext();
                ImGui::TextUnformatted("inner cell");
            }
            facet::GridNext();
            ImGui::TextUnformatted("outer cell");
        });
        const int before = fi::UsageErrorCount();
        facet::GridNext();
        reported = fi::UsageErrorCount() - before;
    });
    session.Frames(2);
    CHECK(reported == 1);
}

// ---- Separator ----------------------------------------------------------------------------------

TEST_CASE("A separator is a hairline across the width, or as tall as the line when vertical")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    float available = 0.0f;
    session.SetUi([&] {
        available = ImGui::GetContentRegionAvail().x;
        facet::Separator();
        session.Track("horizontal");
        facet::Button("Line", {.size = facet::ControlSize::Large});
        session.Track("button");
        ImGui::SameLine();
        facet::Separator({.orientation = facet::Orientation::Vertical, .opaque = true});
        session.Track("vertical");
        ImGui::SameLine();
        ImGui::Button("next");
        session.Track("next");
    });
    session.Frames(2);
    const float hairline = facet::HairlineThickness();
    CHECK(session.ItemRect("horizontal").GetWidth() == doctest::Approx(available));
    CHECK(session.ItemRect("horizontal").GetHeight() == doctest::Approx(hairline));
    CHECK(session.ItemRect("vertical").GetHeight() == doctest::Approx(session.ItemRect("button").GetHeight()));
    CHECK(session.ItemRect("vertical").Min.y == doctest::Approx(session.ItemRect("button").Min.y));
    CHECK(session.ItemRect("next").Min.x > session.ItemRect("vertical").Max.x);
    // Not interactive: no id, no focus.
    CHECK(session.ItemId("horizontal") == 0);
}

TEST_CASE("A separator text is one footnote line, cut to the width, and takes no keyboard focus")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    float line = 0.0f;
    session.SetUi([&] {
        facet::PushTextStyle(facet::TextStyle::Footnote);
        line = ImGui::GetTextLineHeight();
        facet::PopTextStyle();
        ImGui::Button("before");
        session.Track("before");
        facet::SeparatorText("Section");
        session.Track("text");
        facet::SeparatorText("Centered section", {.centered = true});
        InRegion("narrow", 40.0f, [&] {
            facet::SeparatorText("A section title much longer than the region");
            session.Track("narrow");
        }, 40.0f);
        ImGui::Button("after");
        session.Track("after");
    });
    session.Frames(2);
    CHECK(session.ItemRect("text").GetHeight() == doctest::Approx(line));
    CHECK(session.ItemRect("narrow").GetWidth() == doctest::Approx(40.0f));
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("after"));
}

// ---- SplitView ----------------------------------------------------------------------------------

namespace
{

// A split view with a button in each pane. Every test uses its own id: the remembered ratios are
// persistent state, which outlives a session in this process.
struct SplitUi
{
    const char* id = "split";
    float ratio = 0.5f;
    facet::SplitViewOptions options{.minFirst = 100.0f, .minSecond = 100.0f, .width = 600.0f, .height = 200.0f};
    bool callNext = true;
    ImRect view;
    int firstPresses = 0;
    int secondPresses = 0;

    void Ui(facet::test::Session& session)
    {
        ImGui::Button("before");
        session.Track("before");
        facet::BeginSplitView(id, &ratio, options);
        if (ImGui::Button("first", ImVec2(-FLT_MIN, 0.0f)))
            ++firstPresses;
        session.Track("first");
        if (callNext)
        {
            facet::SplitViewNext();
            if (ImGui::Button("second", ImVec2(-FLT_MIN, 0.0f)))
                ++secondPresses;
            session.Track("second");
        }
        facet::EndSplitView();
        view = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        ImGui::Button("after");
        session.Track("after");
    }

    float Band() const { return facet::Px(facet::T().layout.dividerBand); }
    float Room() const { return view.GetWidth() - Band(); }
    // The divider's center for the current ratio (side by side, no clamping in play).
    ImVec2 DividerAt(float r) const
    {
        return ImVec2(view.Min.x + r * Room() + Band() * 0.5f, view.GetCenter().y);
    }
};

} // namespace

TEST_CASE("A split view gives its panes the ratio and a drag of the divider writes it within the minimums")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split drag";
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    CHECK(ui.view.GetWidth() == doctest::Approx(600.0f));
    CHECK(ui.view.GetHeight() == doctest::Approx(200.0f));
    // The first pane ends at the divider.
    CHECK(session.ItemRect("first").Max.x <= ui.DividerAt(0.5f).x);
    CHECK(session.ItemRect("second").Min.x >= ui.DividerAt(0.5f).x);
    const ImVec2 from = ui.DividerAt(0.5f);
    session.Drag({from, ImVec2(from.x + 60.0f, from.y)});
    CHECK(ui.ratio == doctest::Approx(0.5f + 60.0f / ui.Room()).epsilon(0.01));
    // Far past the end: the second pane keeps its minimum.
    session.Drag({ui.DividerAt(ui.ratio), ImVec2(ui.view.Max.x + 100.0f, from.y)});
    CHECK(ui.ratio * ui.Room() == doctest::Approx(ui.Room() - 100.0f).epsilon(0.01));
    // The panes keep working.
    session.Click(session.ItemCenter("second"));
    CHECK(ui.secondPresses == 1);
}

TEST_CASE("A collapsible split view collapses a pane past half its minimum, and Escape cancels a drag")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split collapse";
    ui.options.collapsible = true;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    const ImVec2 from = ui.DividerAt(0.5f);
    session.Drag({from, ImVec2(ui.view.Min.x + 20.0f, from.y)});
    CHECK(ui.ratio == 0.0f);
    // The collapsed pane takes no input: its button is not drawn where the band now is.
    session.Drag({ui.DividerAt(0.0f), ImVec2(ui.view.Max.x - 10.0f, from.y)});
    CHECK(ui.ratio == 1.0f);
    // Escape during a drag puts the ratio from its start back.
    ui.ratio = 0.5f;
    session.Frames(2);
    session.MouseMove(ui.DividerAt(0.5f));
    session.MouseDown();
    session.MouseMove(ImVec2(ui.DividerAt(0.5f).x + 80.0f, from.y));
    CHECK(ui.ratio > 0.55f);
    session.KeyPress(ImGuiKey_Escape);
    CHECK(ui.ratio == doctest::Approx(0.5f));
    session.MouseUp();
    CHECK(ui.ratio == doctest::Approx(0.5f));
}

TEST_CASE("The divider of a split view is a Tab stop between the panes and moves with the keys")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split keys";
    ui.options.collapsible = true;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("first"));
    REQUIRE(ui.firstPresses == 1);
    session.KeyPress(ImGuiKey_Tab);   // shows the focus on the first button
    session.KeyPress(ImGuiKey_Tab);   // to the divider
    CHECK(GImGui->NavId != session.ItemId("first"));
    CHECK(GImGui->NavId != session.ItemId("second"));
    const float step = facet::Px(facet::T().spacing.lg);
    session.KeyPress(ImGuiKey_RightArrow);
    CHECK(ui.ratio * ui.Room() == doctest::Approx(0.5f * ui.Room() + step).epsilon(0.01));
    session.KeyPress(ImGuiKey_LeftArrow | ImGuiMod_Shift);
    CHECK(ui.ratio * ui.Room() == doctest::Approx(0.5f * ui.Room() + step - facet::Px(facet::T().spacing.xs)).epsilon(0.01));
    session.KeyPress(ImGuiKey_Home);
    CHECK(ui.ratio * ui.Room() == doctest::Approx(100.0f).epsilon(0.01));
    session.KeyPress(ImGuiKey_End);
    CHECK(ui.ratio * ui.Room() == doctest::Approx(ui.Room() - 100.0f).epsilon(0.01));
    // Enter collapses the first pane, and brings it back to the ratio it had.
    const float before = ui.ratio;
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.ratio == 0.0f);
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.ratio == doctest::Approx(before));
    // Tab goes on into the second pane.
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("second"));
}

TEST_CASE("A double click on the divider resets the split view to the ratio it first had")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split reset";
    ui.ratio = 0.4f;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    const ImVec2 from = ui.DividerAt(0.4f);
    session.Drag({from, ImVec2(from.x + 90.0f, from.y)});
    REQUIRE(ui.ratio > 0.5f);
    session.DoubleClick(ui.DividerAt(ui.ratio));
    CHECK(ui.ratio == doctest::Approx(0.4f));
}

TEST_CASE("A split view keeps its ratio across a resize and holds a parent smaller than both minimums")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split resize";
    ui.ratio = 0.3f;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    CHECK(session.ItemRect("second").Min.x - ui.view.Min.x == doctest::Approx(0.3f * ui.Room() + ui.Band()).epsilon(0.02));
    ui.options.width = 760.0f;
    session.Frames(2);
    CHECK(session.ItemRect("second").Min.x - ui.view.Min.x == doctest::Approx(0.3f * ui.Room() + ui.Band()).epsilon(0.02));
    CHECK(ui.ratio == 0.3f);
    // Smaller than both minimums: the panes share the room by their minimums and nothing overlaps.
    ui.options.width = 120.0f;
    ui.options.orientation = facet::Orientation::Vertical;
    ui.options.height = 120.0f;
    session.Frames(2);
    CHECK(session.ItemRect("first").Max.y <= session.ItemRect("second").Min.y);
    CHECK(session.ItemRect("second").Max.y <= ui.view.Max.y + 0.5f);
    const ImVec2 band(ui.view.GetCenter().x, ui.view.Min.y + (ui.view.GetHeight() - ui.Band()) * 0.5f + ui.Band() * 0.5f);
    session.Drag({band, ImVec2(band.x, band.y + 30.0f)});
    CHECK(ui.ratio == 0.3f);
}

TEST_CASE("A split view stacks its panes in a Compact width")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split compact";
    ui.options.width = facet::T().layout.regularFrom * 0.75f;
    ui.options.height = 300.0f;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    CHECK(session.ItemRect("second").Min.y > session.ItemRect("first").Max.y);
    CHECK(session.ItemRect("second").Min.x == doctest::Approx(session.ItemRect("first").Min.x));
}

TEST_CASE("A split view writes its saved ratio back once in a later run")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    SplitUi ui;
    ui.id = "split restart";
    ImGuiID id = 0;
    session.SetUi([&] { id = ImGui::GetID(ui.id); });
    session.Frame();
    // What an ini file of an earlier run holds.
    char record[64];
    std::snprintf(record, sizeof(record), "SplitView,0x%08X", id);
    fi::StateStore& store = fi::GlobalStateStore();
    REQUIRE(store.BeginRecord(record));
    store.RecordLine("ratio=0.7000");
    session.SetUi([&] { ui.Ui(session); });
    session.Frame();
    CHECK(ui.ratio == doctest::Approx(0.7f));
    // Only once: the caller's later writes stand.
    ui.ratio = 0.2f;
    session.Frames(2);
    CHECK(ui.ratio == doctest::Approx(0.2f));
}

TEST_CASE("Split views leave every stack balanced, nested, disabled, with one pane and outside a frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    const int errorsBefore = fi::UsageErrorCount();
    float inner = 0.5f;
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::BeginSplitView("outer", &v.ratio, {.height = 200.0f});
            ImGui::TextUnformatted("first");
            facet::SplitViewNext();
            facet::BeginSplitView("inner", &inner, {.orientation = facet::Orientation::Vertical});
            ImGui::TextUnformatted("inner first");
            facet::SplitViewNext();
            ImGui::TextUnformatted("inner second");
            facet::EndSplitView();
            facet::EndSplitView();
        });
        ImGui::BeginDisabled();
        CHECK_BALANCED({
            facet::SplitViewScope split("disabled", &v.ratio, {.height = 100.0f});
            ImGui::Button("inside");
        });
        ImGui::EndDisabled();
        CHECK_BALANCED({
            facet::BeginSplitView("null", nullptr, {.height = 100.0f});
            facet::EndSplitView();
        });
    });
    session.Frames(2);
    CHECK(fi::UsageErrorCount() == errorsBefore);
    CHECK(fi::OpenScopeCount() == 0);
    facet::BeginSplitView("outside", &inner);
    facet::SplitViewNext();
    facet::EndSplitView();
    CHECK(fi::OpenScopeCount() == 0);
}

// ---- DependentGroup -----------------------------------------------------------------------------

namespace
{

// A parent toggle, a dependent group with a button, and a button after it.
struct DependentUi
{
    bool parent = false;
    facet::DependentGroupOptions options;
    bool shown = false;
    int presses = 0;

    void Ui(facet::test::Session& session)
    {
        facet::Toggle("Parent", &parent);
        session.Track("parent");
        shown = facet::BeginDependentGroup("group", parent, options);
        if (shown)
        {
            if (facet::Button("Child"))
                ++presses;
            session.Track("child");
            facet::EndDependentGroup();
        }
        facet::Button("After");
        session.Track("after");
    }
};

} // namespace

TEST_CASE("A dependent group indents its content and disables it while the parent is off")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    DependentUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    REQUIRE(ui.shown);
    const float indent = facet::Px(facet::T().spacing.lg);
    CHECK(session.ItemRect("child").Min.x - session.ItemRect("parent").Min.x == doctest::Approx(indent));
    session.Click(session.ItemCenter("child"));
    CHECK(ui.presses == 0);
    // The keyboard goes from the parent straight past the disabled content.
    session.Click(session.ItemCenter("parent"));
    REQUIRE(ui.parent);
    session.Click(session.ItemCenter("parent"));
    REQUIRE_FALSE(ui.parent);
    session.KeyPress(ImGuiKey_Tab);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("after"));
    // On: the content takes the mouse and the keyboard.
    session.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    session.KeyPress(ImGuiKey_Space);
    REQUIRE(ui.parent);
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("child"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK(ui.presses == 1);
    // Without indent the content starts with the parent.
    ui.options.indent = false;
    session.Frames(2);
    CHECK(session.ItemRect("child").Min.x == doctest::Approx(session.ItemRect("parent").Min.x));
}

TEST_CASE("A dependent group in Hide mode collapses with an animated height and then skips its content")
{
    ThemeGuard guard;
    facet::Theme theme = facet::T();
    theme.motion.reduceMotion = false;
    theme.motion.scale = 1.0f;
    facet::SetTheme(theme, false);
    facet::test::Session session;
    REQUIRE(session.Ready());
    DependentUi ui;
    ui.parent = true;
    ui.options.mode = facet::DependentMode::Hide;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(30);
    REQUIRE(ui.shown);
    const float open = session.ItemRect("after").Min.y;
    ui.parent = false;
    session.Frames(2);
    // On the way: still submitted, and "After" moves up.
    CHECK(ui.shown);
    const float closing = session.ItemRect("after").Min.y;
    CHECK(closing < open);
    session.Frames(60);
    CHECK_FALSE(ui.shown);
    CHECK(session.ItemRect("after").Min.y < closing);
    // Back on: it opens again.
    ui.parent = true;
    session.Frames(60);
    CHECK(ui.shown);
    CHECK(session.ItemRect("after").Min.y == doctest::Approx(open));
}

TEST_CASE("Dependent groups leave every stack balanced, nested, disabled and outside a frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    const int errorsBefore = fi::UsageErrorCount();
    session.SetUi([&] {
        CHECK_BALANCED({
            if (facet::BeginDependentGroup("outer", false))
            {
                if (facet::BeginDependentGroup("inner", true, {.mode = facet::DependentMode::Hide}))
                {
                    facet::BeginSettingsRow("Row");
                    ImGui::Button("##value");
                    facet::EndSettingsRow();
                    facet::EndDependentGroup();
                }
                facet::EndDependentGroup();
            }
        });
        CHECK_BALANCED({
            facet::DependentGroupScope group("scoped", true, {.indent = false});
            ImGui::TextUnformatted("content");
        });
        CHECK_BALANCED(CHECK_FALSE(facet::BeginDependentGroup("hidden", false, {.mode = facet::DependentMode::Hide})));
    });
    session.Frames(2);
    CHECK(fi::UsageErrorCount() == errorsBefore);
    CHECK(fi::OpenScopeCount() == 0);
    CHECK_FALSE(facet::BeginDependentGroup("outside", true));
    CHECK(fi::OpenScopeCount() == 0);
}

// ---- Flow ---------------------------------------------------------------------------------------

namespace
{

// A flow of `count` fixed-size buttons; records where each landed and which ones FlowNext let in.
struct FlowUi
{
    static constexpr int kMax = 8;
    int count = 5;
    float itemWidth = 100.0f;
    facet::FlowOptions options{.width = 330.0f};
    ImRect items[kMax];
    bool shown[kMax] = {};
    ImRect flow;

    void Ui()
    {
        facet::BeginFlow("flow", options);
        for (int i = 0; i < count; ++i)
        {
            shown[i] = facet::FlowNext();
            if (!shown[i])
                continue;
            ImGui::PushID(i);
            ImGui::Button("##item", ImVec2(itemWidth, 20.0f));
            items[i] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            ImGui::PopID();
        }
        facet::EndFlow();
        flow = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    }
};

} // namespace

TEST_CASE("A flow wraps its items onto new lines with the gap between items and lines")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    FlowUi ui;
    session.SetUi([&] { ui.Ui(); });
    session.Frames(3);
    const float gap = facet::Px(facet::T().spacing.sm);
    for (int i = 0; i < ui.count; ++i)
        CHECK(ui.shown[i]);
    CHECK(ui.items[1].Min.x - ui.items[0].Max.x == doctest::Approx(gap));
    CHECK(ui.items[2].Min.y == doctest::Approx(ui.items[0].Min.y));
    // 3 x 100 + 2 gaps fit 330; the fourth wraps.
    CHECK(ui.items[3].Min.x == doctest::Approx(ui.items[0].Min.x));
    CHECK(ui.items[3].Min.y == doctest::Approx(ui.items[0].Max.y + gap));
    CHECK(ui.flow.GetWidth() == doctest::Approx(330.0f));
    CHECK(ui.flow.Max.y == doctest::Approx(ui.items[4].Max.y));
}

TEST_CASE("A flow with a line limit counts the items that do not fit in a chip")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    FlowUi ui;
    ui.options.maxLines = 1;
    session.SetUi([&] { ui.Ui(); });
    session.Frames(4);
    // The third item would fit alone, but not with the chip after it.
    CHECK(ui.shown[0]);
    CHECK(ui.shown[1]);
    CHECK_FALSE(ui.shown[2]);
    CHECK_FALSE(ui.shown[3]);
    CHECK_FALSE(ui.shown[4]);
    // One line, and the chip stays inside the width.
    CHECK(ui.flow.GetHeight() < 40.0f);
    CHECK(ui.flow.Max.x <= ui.flow.Min.x + 330.0f + 0.5f);
    // Room for everything: nothing is hidden.
    ui.options.maxLines = 0;
    session.Frames(2);
    CHECK(ui.shown[4]);
}

TEST_CASE("A flow places its lines by align and spreads them with Stretch")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    FlowUi ui;
    ui.count = 2;
    ui.options.align = facet::LayoutAlign::Center;
    session.SetUi([&] { ui.Ui(); });
    session.Frames(3);
    const float gap = facet::Px(facet::T().spacing.sm);
    const float used = 200.0f + gap;
    CHECK(ui.items[0].Min.x - ui.flow.Min.x == doctest::Approx((330.0f - used) * 0.5f));
    ui.options.align = facet::LayoutAlign::End;
    session.Frames(2);
    CHECK(ui.items[1].Max.x == doctest::Approx(ui.flow.Min.x + 330.0f));
    // Stretch spreads every line but the last.
    ui.count = 5;
    ui.options.align = facet::LayoutAlign::Stretch;
    session.Frames(3);
    CHECK(ui.items[0].Min.x == doctest::Approx(ui.flow.Min.x));
    CHECK(ui.items[2].Max.x == doctest::Approx(ui.flow.Min.x + 330.0f));
    CHECK(ui.items[4].Min.x - ui.items[3].Max.x == doctest::Approx(gap));
}

TEST_CASE("A flow holds at a width of a few pixels, with no item and with one, at every scale")
{
    ScaleGuard scale;
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    FlowUi ui;
    ui.options.width = 3.0f;
    session.SetUi([&] { CHECK_BALANCED(ui.Ui()); });
    for (const float uiScale : {0.75f, 1.0f, 2.0f})
    {
        CAPTURE(uiScale);
        facet::SetUiScale(uiScale);
        ui.count = 3;
        session.Frames(3);
        // One item per line, none overlapping.
        CHECK(ui.items[1].Min.y > ui.items[0].Max.y);
        CHECK(ui.items[2].Min.y > ui.items[1].Max.y);
        ui.count = 1;
        session.Frames(2);
        CHECK(ui.flow.GetHeight() == doctest::Approx(20.0f));
        ui.count = 0;
        session.Frames(2);
        CHECK(ui.flow.GetHeight() == doctest::Approx(0.0f));
    }
}

TEST_CASE("Flows nest, and a stray FlowNext is reported")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    int reported = 0;
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::FlowScope outer("outer", {.maxLines = 2});
            if (facet::FlowNext())
            {
                facet::FlowScope inner("inner", {.width = 120.0f});
                if (facet::FlowNext())
                    ImGui::TextUnformatted("inner item");
            }
            if (facet::FlowNext())
                ImGui::TextUnformatted("outer item");
        });
        const int before = fi::UsageErrorCount();
        CHECK_FALSE(facet::FlowNext());
        reported = fi::UsageErrorCount() - before;
    });
    session.Frames(2);
    CHECK(reported == 1);
}

// ---- ListDetail ---------------------------------------------------------------------------------

TEST_CASE("A list-detail shows one pane in a Compact width and both otherwise")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    struct Shown
    {
        bool list = false;
        bool detail = false;
    };
    Shown compactList;
    Shown compactDetail;
    Shown regular;
    const auto run = [](const char* id, bool detailOpen) {
        Shown shown;
        facet::BeginListDetail(id, &detailOpen, {.height = facet::T().metrics.controlHeightLarge});
        shown.list = facet::BeginListPane();
        if (shown.list)
            facet::EndListPane();
        shown.detail = facet::BeginDetailPane();
        if (shown.detail)
            facet::EndDetailPane();
        facet::EndListDetail();
        return shown;
    };
    session.SetUi([&] {
        const facet::Theme& theme = facet::T();
        const float height = facet::Px(theme.metrics.controlHeightLarge * 4.0f);
        ImGui::BeginChild("compact", ImVec2(facet::Px(theme.layout.regularFrom * 0.5f), height));
        CHECK(facet::AvailableWidthClass() == facet::WidthClass::Compact);
        compactList = run("list", false);
        compactDetail = run("detail", true);
        ImGui::EndChild();
        ImGui::BeginChild("regular", ImVec2(facet::Px(theme.layout.regularFrom + 40.0f), height));
        CHECK(facet::AvailableWidthClass() != facet::WidthClass::Compact);
        regular = run("both", true);
        ImGui::EndChild();
    });
    session.Frame();
    CHECK(compactList.list);
    CHECK_FALSE(compactList.detail);
    CHECK_FALSE(compactDetail.list);
    CHECK(compactDetail.detail);
    CHECK(regular.list);
    CHECK(regular.detail);
}

TEST_CASE("An outer list-detail keeps its state past a nested one")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    bool outerList = false;
    bool innerDetail = false;
    bool outerDetail = true;
    session.SetUi([&] {
        const facet::Theme& theme = facet::T();
        const float height = facet::Px(theme.metrics.controlHeightLarge * 8.0f);
        ImGui::BeginChild("compact", ImVec2(facet::Px(theme.layout.regularFrom * 0.5f), height));
        CHECK(facet::AvailableWidthClass() == facet::WidthClass::Compact);
        CHECK_BALANCED({
            bool outerOpen = false;
            bool innerOpen = true;
            facet::BeginListDetail("outer", &outerOpen);
            outerList = facet::BeginListPane();
            if (outerList)
            {
                facet::BeginListDetail("inner", &innerOpen);
                if (facet::BeginListPane())
                    facet::EndListPane();
                innerDetail = facet::BeginDetailPane();
                if (innerDetail)
                    facet::EndDetailPane();
                facet::EndListDetail();
                facet::EndListPane();
            }
            outerDetail = facet::BeginDetailPane();
            if (outerDetail)
                facet::EndDetailPane();
            facet::EndListDetail();
        });
        ImGui::EndChild();
    });
    session.Frame();
    CHECK(outerList);
    CHECK(innerDetail);
    CHECK_FALSE(outerDetail);
}

namespace
{

// A list-detail in a region `width` pixels wide: an entry button in the list opens the detail.
struct ListDetailUi
{
    float width = 600.0f;
    bool detailOpen = false;
    int detailPresses = 0;
    bool list = false;
    bool detail = false;

    void Ui(facet::test::Session& session)
    {
        InRegion("region", width, [&] {
            ImGui::Button("before list");
            session.Track("before list");
            facet::BeginListDetail("messages", &detailOpen, {.height = 240.0f});
            list = facet::BeginListPane();
            if (list)
            {
                if (ImGui::Button("entry", ImVec2(-FLT_MIN, 0.0f)))
                    detailOpen = true;
                session.Track("entry");
                facet::EndListPane();
            }
            detail = facet::BeginDetailPane();
            if (detail)
            {
                session.Track("back");  // the back button in a Compact width, else the pane's first item
                if (ImGui::Button("detail button"))
                    ++detailPresses;
                session.Track("detail");
                facet::EndDetailPane();
            }
            facet::EndListDetail();
            session.Track("view");
        });
    }
};

} // namespace

TEST_CASE("A list-detail puts the list beside the detail with its list width")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ListDetailUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    REQUIRE(ui.list);
    REQUIRE(ui.detail);
    const facet::Theme& theme = facet::T();
    const ImRect view = session.ItemRect("view");
    CHECK(view.GetWidth() == doctest::Approx(600.0f));
    CHECK(view.GetHeight() == doctest::Approx(240.0f));
    const float listWidth = facet::Px(theme.layout.labelColumn + theme.layout.minRowControl);
    CHECK(session.ItemRect("entry").Max.x <= view.Min.x + listWidth);
    CHECK(session.ItemRect("detail").Min.x >= view.Min.x + listWidth + facet::Px(theme.layout.dividerBand));
    CHECK(session.ItemRect("detail").Min.y == doctest::Approx(session.ItemRect("entry").Min.y));
}

TEST_CASE("A compact list-detail opens the detail with a back button that writes the flag")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ListDetailUi ui;
    ui.width = facet::Px(facet::T().layout.regularFrom * 0.75f);
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    REQUIRE(ui.list);
    REQUIRE_FALSE(ui.detail);
    session.Click(session.ItemCenter("entry"));
    REQUIRE(ui.detailOpen);
    session.Frames(2);
    CHECK_FALSE(ui.list);
    CHECK(ui.detail);
    // The back button sits above the content and writes the flag.
    const ImRect back = session.ItemRect("back");
    CHECK(session.ItemRect("detail").Min.y > back.Min.y);
    session.Click(back.GetCenter());
    CHECK_FALSE(ui.detailOpen);
    session.Frames(2);
    CHECK(ui.list);
}

TEST_CASE("Opening a compact detail by keyboard moves the focus to its back button")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ListDetailUi ui;
    ui.width = facet::Px(facet::T().layout.regularFrom * 0.75f);
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("before list"));
    session.KeyPress(ImGuiKey_Tab);  // shows the focus on the button
    session.KeyPress(ImGuiKey_Tab);  // into the list
    REQUIRE(ImGui::GetFocusID() == session.ItemId("entry"));
    session.KeyPress(ImGuiKey_Enter);
    REQUIRE(ui.detailOpen);
    session.Frames(3);
    CHECK(ImGui::GetFocusID() == session.ItemId("back"));
    session.KeyPress(ImGuiKey_Enter);
    CHECK_FALSE(ui.detailOpen);
}

TEST_CASE("List-details leave every stack balanced, disabled, with a null flag and outside a frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    const int errorsBefore = fi::UsageErrorCount();
    session.SetUi([&] {
        ImGui::BeginDisabled();
        CHECK_BALANCED({
            facet::ListDetailScope view("disabled", &v.closed, {.height = 100.0f});
            if (facet::ListPaneScope list; list)
                ImGui::Button("item");
            if (facet::DetailPaneScope detail; detail)
                ImGui::Button("detail");
        });
        ImGui::EndDisabled();
        CHECK_BALANCED({
            facet::BeginListDetail("null", nullptr, {.height = 100.0f});
            if (facet::BeginListPane())
                facet::EndListPane();
            facet::EndListDetail();
        });
    });
    session.Frames(2);
    CHECK(fi::UsageErrorCount() == errorsBefore);
    CHECK(fi::OpenScopeCount() == 0);
    facet::BeginListDetail("outside", &v.closed);
    CHECK_FALSE(facet::BeginListPane());
    facet::EndListDetail();
    CHECK(fi::OpenScopeCount() == 0);
}

// ---- Panels -------------------------------------------------------------------------------------

namespace
{

// Three panels with a button each. Every test uses its own id: the collapsed states are persistent.
struct PanelsUi
{
    const char* id = "panels";
    float sizes[3] = {0.25f, 0.5f, 0.25f};
    facet::PanelsOptions options{.width = 700.0f, .height = 200.0f};
    bool collapsible[3] = {true, false, true};
    bool open[3] = {};
    int presses[3] = {};

    void Ui(facet::test::Session& session)
    {
        ImGui::Button("before");
        session.Track("before");
        facet::BeginPanels(id, sizes, options);
        const char* const titles[] = {"First", "Second", "Third"};
        const char* const names[] = {"p0", "p1", "p2"};
        for (int i = 0; i < 3; ++i)
        {
            open[i] = facet::BeginPanel(titles[i], {.collapsible = collapsible[i]});
            session.Track(names[i]);  // the header, or the strip's button while collapsed
            if (open[i])
            {
                if (ImGui::Button("button", ImVec2(-FLT_MIN, 0.0f)))
                    ++presses[i];
                char name[16];
                std::snprintf(name, sizeof(name), "b%d", i);
                session.Track(name);
                facet::EndPanel();
            }
        }
        facet::EndPanels();
        session.Track("view");
    }
};

} // namespace

TEST_CASE("Panels share the view by their sizes and a divider moves room between its neighbours only")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    PanelsUi ui;
    ui.id = "panels share";
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    const float band = facet::Px(facet::T().layout.dividerBand);
    const float room = 700.0f - band * 2.0f;
    CHECK(session.ItemRect("b0").GetWidth() <= room * 0.25f + 0.5f);
    CHECK(session.ItemRect("b1").Min.x > session.ItemRect("b0").Max.x);
    CHECK(session.ItemRect("b1").GetWidth() > session.ItemRect("b0").GetWidth() * 1.8f);
    // Drag the first divider 50 pixels right: the first two entries move, the sum stays, the third stays.
    const float x = session.ItemRect("view").Min.x + room * 0.25f + band * 0.5f;
    const float y = session.ItemRect("view").GetCenter().y;
    session.Drag({ImVec2(x, y), ImVec2(x + 50.0f, y)});
    CHECK(ui.sizes[0] + ui.sizes[1] == doctest::Approx(0.75f));
    CHECK(ui.sizes[0] == doctest::Approx(0.25f + 50.0f / room).epsilon(0.02));
    CHECK(ui.sizes[2] == 0.25f);
}

TEST_CASE("A collapsible panel collapses to a strip from its header and expands from the strip")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    PanelsUi ui;
    ui.id = "panels collapse";
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    const float before = session.ItemRect("b1").GetWidth();
    session.Click(session.ItemCenter("p0"));
    session.Frames(2);
    CHECK_FALSE(ui.open[0]);
    // The strip is one header height wide; the middle panel takes the room.
    CHECK(session.ItemRect("p0").GetWidth() <= facet::Px(facet::T().layout.panelHeaderHeight) + 0.5f);
    CHECK(session.ItemRect("b1").GetWidth() > before);
    CHECK(ui.sizes[0] == 0.25f);
    session.Click(session.ItemCenter("p0"));
    session.Frames(2);
    CHECK(ui.open[0]);
    // A panel that is not collapsible ignores clicks on its header.
    session.Click(session.ItemCenter("p1"));
    session.Frames(2);
    CHECK(ui.open[1]);
}

TEST_CASE("Panel headers and dividers work by keyboard")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    PanelsUi ui;
    ui.id = "panels keys";
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("before"));
    session.KeyPress(ImGuiKey_Tab);  // shows the focus on the button
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("p0"));
    session.KeyPress(ImGuiKey_Tab);
    CHECK(ImGui::GetFocusID() == session.ItemId("b0"));
    session.KeyPress(ImGuiKey_Tab);  // the divider between the first and second panel
    const float first = ui.sizes[0];
    session.KeyPress(ImGuiKey_RightArrow);
    CHECK(ui.sizes[0] > first);
    CHECK(ui.sizes[0] + ui.sizes[1] == doctest::Approx(0.75f));
    session.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    session.KeyPress(ImGuiKey_Tab | ImGuiMod_Shift);
    CHECK(ImGui::GetFocusID() == session.ItemId("p0"));
    session.KeyPress(ImGuiKey_Enter);
    session.Frames(2);
    CHECK_FALSE(ui.open[0]);
}

TEST_CASE("Horizontal panels stack in a Compact width")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    PanelsUi ui;
    ui.id = "panels compact";
    ui.options.width = facet::T().layout.regularFrom * 0.75f;
    ui.options.height = 400.0f;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    CHECK(session.ItemRect("p1").Min.y > session.ItemRect("b0").Max.y);
    CHECK(session.ItemRect("p1").Min.x == doctest::Approx(session.ItemRect("p0").Min.x));
}

TEST_CASE("Panels leave every stack balanced, nested, disabled and outside a frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    int reported = 0;
    session.SetUi([&] {
        CHECK_BALANCED({
            facet::PanelsScope panels("outer", v.sizes, {.height = 200.0f});
            if (facet::PanelScope panel("One"); panel)
            {
                float inner[2] = {0.5f, 0.5f};
                facet::PanelsScope nested("inner", inner, {.orientation = facet::Orientation::Vertical});
                if (facet::PanelScope a("A"); a)
                    ImGui::TextUnformatted("a");
            }
            ImGui::BeginDisabled();
            if (facet::PanelScope panel("Two", {.icon = facet::Icon("layers")}); panel)
                ImGui::Button("disabled");
            ImGui::EndDisabled();
        });
        const int before = fi::UsageErrorCount();
        float one[1] = {1.0f};
        facet::BeginPanels("one", one, {.height = 100.0f});
        if (facet::BeginPanel("Only"))
            facet::EndPanel();
        CHECK_FALSE(facet::BeginPanel("Extra"));
        facet::EndPanels();
        reported = fi::UsageErrorCount() - before;
    });
    session.Frames(2);
    CHECK(reported == 1);
    CHECK(fi::OpenScopeCount() == 0);
    facet::BeginPanels("outside", v.sizes);
    CHECK_FALSE(facet::BeginPanel("x"));
    facet::EndPanels();
    CHECK(fi::OpenScopeCount() == 0);
}

// ---- ItemGrid -----------------------------------------------------------------------------------

namespace
{

// A button, an item grid and a button; records the tiles of the latest frame.
struct ItemGridUi
{
    static constexpr int kTracked = 12;
    int count = 40;
    bool selectable = true;
    facet::ItemGridOptions options{.minTileWidth = 72.0f, .width = 420.0f, .height = 300.0f};
    ImGuiSelectionBasicStorage selection;
    bool open = false;
    int submitted = 0;
    int activated = -1;
    ImRect tiles[kTracked];

    void Ui(facet::test::Session& session)
    {
        ImGui::Button("before");
        session.Track("before");
        submitted = 0;
        open = facet::BeginItemGrid("grid", count, selectable ? &selection : nullptr, options);
        session.Track("grid");
        if (open)
        {
            facet::RowRange range;
            char name[16];
            while (facet::NextVisibleRows(&range))
                for (int i = range.first; i < range.last; ++i)
                {
                    ++submitted;
                    if (facet::ItemGridTile(i))
                        activated = i;
                    if (i < kTracked)
                    {
                        tiles[i] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
                        std::snprintf(name, sizeof(name), "tile%d", i);
                        session.Track(name);
                    }
                }
            facet::EndItemGrid();
        }
        ImGui::Button("after");
        session.Track("after");
    }
};

} // namespace

TEST_CASE("An item grid fits as many tiles of the minimum width as it can and makes them square")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ItemGridUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    REQUIRE(ui.open);
    const float gap = facet::Px(facet::T().spacing.sm);
    const float tile = ui.tiles[0].GetWidth();
    CHECK(tile >= 72.0f);
    CHECK(ui.tiles[0].GetHeight() == doctest::Approx(tile));
    int columns = 1;
    while (columns < ItemGridUi::kTracked && ui.tiles[columns].Min.y == ui.tiles[0].Min.y)
        ++columns;
    CHECK(columns == static_cast<int>(std::floor((ui.tiles[0].GetWidth() * columns + gap * (columns - 1) + gap) /
                                                 (72.0f + gap))));
    CHECK(ui.tiles[1].Min.x - ui.tiles[0].Max.x == doctest::Approx(gap));
    CHECK(ui.tiles[columns].Min.x == doctest::Approx(ui.tiles[0].Min.x));
    CHECK(ui.tiles[columns].Min.y == doctest::Approx(ui.tiles[0].Max.y + gap));
    // Taller tiles with an aspect.
    ui.options.tileAspect = 1.5f;
    session.Frames(2);
    CHECK(ui.tiles[0].GetHeight() == doctest::Approx(std::round(ui.tiles[0].GetWidth() * 1.5f)));
}

TEST_CASE("An item grid submits only its visible tiles")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ItemGridUi ui;
    ui.count = 100000;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    REQUIRE(ui.open);
    CHECK(ui.submitted > 0);
    CHECK(ui.submitted < 200);
    // A line cut by the bottom edge is handed out too: 300 pixels hold more than three lines.
    int columns = 1;
    while (columns < ItemGridUi::kTracked && ui.tiles[columns].Min.y == ui.tiles[0].Min.y)
        ++columns;
    CHECK(ui.submitted >= columns * 4);
    // Scrolled to the end, the last tiles are handed out.
    session.Wheel(session.ItemCenter("grid"), -100000.0f);
    session.Frames(30);
    CHECK(ui.submitted < 200);
}

TEST_CASE("An item grid selects with clicks and moves in two dimensions with the arrows")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    ItemGridUi ui;
    session.SetUi([&] { ui.Ui(session); });
    session.Frames(2);
    session.Click(session.ItemCenter("tile2"));
    CHECK(ui.selection.Size == 1);
    CHECK(ui.selection.Contains(2));
    session.MouseMove(session.ItemCenter("tile4"));
    session.KeyDown(ImGuiMod_Ctrl);
    session.MouseDown();
    session.MouseUp();
    session.KeyUp(ImGuiMod_Ctrl);
    CHECK(ui.selection.Size == 2);
    CHECK(ui.selection.Contains(4));
    // Down moves a whole line; Right wraps at its end.
    session.Click(session.ItemCenter("tile0"));
    session.KeyPress(ImGuiKey_DownArrow);
    session.Frames(2);
    int columns = 1;
    while (columns < ItemGridUi::kTracked && ui.tiles[columns].Min.y == ui.tiles[0].Min.y)
        ++columns;
    CHECK(ui.selection.Size == 1);
    CHECK(ui.selection.Contains(columns));
    // Double click activates a tile.
    session.DoubleClick(session.ItemCenter("tile3"));
    CHECK(ui.activated == 3);
}

TEST_CASE("An item grid is one Tab stop, with and without a selection, and End jumps to the last tile")
{
    ReducedMotion motion;
    facet::test::Session session;
    REQUIRE(session.Ready());
    ItemGridUi ui;
    session.SetUi([&] { ui.Ui(session); });
    for (const bool selectable : {true, false})
    {
        CAPTURE(selectable);
        ui.selectable = selectable;
        session.Frames(2);
        session.Click(session.ItemCenter("before"));
        session.KeyPress(ImGuiKey_Tab);  // shows the focus on the button
        session.KeyPress(ImGuiKey_Tab);
        session.Frames(2);
        CHECK(GImGui->NavId == session.ItemId("tile0"));
        session.KeyPress(ImGuiKey_Tab);
        session.Frames(2);
        CHECK(GImGui->NavId == session.ItemId("after"));
    }
    ui.selectable = true;
    session.Frames(2);
    session.Click(session.ItemCenter("tile1"));
    session.KeyPress(ImGuiKey_End);
    session.Frames(2);
    CHECK(ui.selection.Size == 1);
    CHECK(ui.selection.Contains(ui.count - 1));
}

TEST_CASE("An item grid shows its loading, error and empty states in its place")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ItemGridUi ui;
    session.SetUi([&] { ui.Ui(session); });
    for (const facet::DataState state : {facet::DataState::Loading, facet::DataState::Error})
    {
        ui.options.state = state;
        session.Frames(2);
        CHECK_FALSE(ui.open);
        CHECK(session.ItemRect("grid").GetHeight() == doctest::Approx(300.0f));
    }
    ui.options.state = facet::DataState::Ready;
    ui.count = 0;
    session.Frames(2);
    CHECK_FALSE(ui.open);
    CHECK(session.ItemRect("grid").GetHeight() == doctest::Approx(300.0f));
    ui.count = 1;
    session.Frames(2);
    CHECK(ui.open);
    CHECK(ui.submitted == 1);
}

TEST_CASE("An item grid holds at a width of a few pixels and at every scale, and leaves the stacks balanced")
{
    ScaleGuard scale;
    facet::test::Session session;
    REQUIRE(session.Ready());
    Values v;
    ItemGridUi ui;
    ui.options.width = 3.0f;
    session.SetUi([&] { CHECK_BALANCED(ui.Ui(session)); });
    for (const float uiScale : {0.75f, 1.0f, 2.0f})
    {
        CAPTURE(uiScale);
        facet::SetUiScale(uiScale);
        session.Frames(2);
        REQUIRE(ui.open);
        // One column of tiles at least a pixel wide, none overlapping.
        CHECK(ui.tiles[0].GetWidth() >= 1.0f);
        CHECK(ui.tiles[1].Min.y >= ui.tiles[0].Max.y);
    }
    CHECK(fi::OpenScopeCount() == 0);
}
