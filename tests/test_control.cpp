// The control anatomy block (src/internal/control.h): metrics per control size, the fill
// feedback, fitted text, labels in front and above, the message line and the error records that
// ValidationSummary reads.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <facet/facet.h>

#include "internal/control.h"
#include "widgets/pickers/color_model.h"
#include "support/session.h"

TEST_CASE("Control metrics follow the control size and the tokens")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    const facet::Theme& t = facet::T();
    const facet::internal::ControlMetrics smallMetrics = facet::internal::GetControlMetrics(facet::ControlSize::Small);
    const facet::internal::ControlMetrics regularMetrics = facet::internal::GetControlMetrics(facet::ControlSize::Regular);
    const facet::internal::ControlMetrics largeMetrics = facet::internal::GetControlMetrics(facet::ControlSize::Large);
    CHECK(smallMetrics.height == doctest::Approx(facet::ControlHeight(facet::ControlSize::Small)));
    CHECK(largeMetrics.height == doctest::Approx(facet::ControlHeight(facet::ControlSize::Large)));
    CHECK(smallMetrics.paddingX == doctest::Approx(facet::Px(t.spacing.sm)));
    CHECK(regularMetrics.paddingX == doctest::Approx(facet::Px(t.spacing.md)));
    CHECK(largeMetrics.paddingX == doctest::Approx(facet::Px(t.spacing.lg)));
    CHECK(smallMetrics.textStyle == facet::TextStyle::Footnote);
    CHECK(regularMetrics.textStyle == facet::TextStyle::Body);
    CHECK(regularMetrics.radius == doctest::Approx(facet::Px(t.radii.control)));
    // Inherit resolves through the control size stack.
    facet::PushControlSize(facet::ControlSize::Large);
    CHECK(facet::internal::GetControlMetrics(facet::ControlSize::Inherit).size == facet::ControlSize::Large);
    facet::PopControlSize();
}

TEST_CASE("StateFill is the rest color at rest and the disabled fill while disabled")
{
    const facet::Colors& c = facet::T().colors;
    facet::internal::ItemState item;
    const ImVec4 rest = facet::internal::StateFill(c.accent, c.accentHover, c.accentPressed, item);
    CHECK(facet::ToU32(rest) == facet::ToU32(c.accent));
    item.pressAmount = 1.0f;
    const ImVec4 pressed = facet::internal::StateFill(c.accent, c.accentHover, c.accentPressed, item);
    CHECK(facet::ToU32(pressed) == facet::ToU32(c.accentPressed));
    item.disabled = true;
    CHECK(facet::ToU32(facet::internal::StateFill(c.accent, c.accentHover, c.accentPressed, item)) ==
          facet::ToU32(c.fill[3]));
}

TEST_CASE("An error replaces the help text, and an empty text is no message")
{
    using facet::internal::PickControlMessage;
    CHECK(PickControlMessage(nullptr, nullptr).IsSet() == false);
    CHECK(PickControlMessage("", "").IsSet() == false);
    const facet::internal::ControlMessage help = PickControlMessage(nullptr, "Help");
    CHECK(help.IsSet());
    CHECK_FALSE(help.error);
    const facet::internal::ControlMessage error = PickControlMessage("Wrong", "Help");
    CHECK(error.error);
    CHECK(std::string(error.text) == "Wrong");
    CHECK(PickControlMessage("", "Help").error == false);
}

TEST_CASE("Text fits its width with an ellipsis and labels take their share")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    facet::internal::FittedText fits;
    facet::internal::FittedText cut;
    facet::internal::FrontLabel front;
    facet::internal::FrontLabel none;
    facet::internal::AboveLabel above;
    float total = 0.0f;
    float gap = 0.0f;
    session.SetUi([&] {
        facet::internal::ControlTextScope text(facet::TextStyle::Body);
        fits = facet::internal::FitText("Short", nullptr, 1000.0f);
        cut = facet::internal::FitText("A label far too long for its box", nullptr, facet::Px(60.0f));
        total = facet::Px(120.0f);
        gap = facet::Px(facet::T().spacing.sm);
        front = facet::internal::MeasureFrontLabel("A label far too long for its box##field", facet::ControlSize::Regular,
                                                  total);
        none = facet::internal::MeasureFrontLabel("##field", facet::ControlSize::Regular, total);
        above = facet::internal::MeasureAboveLabel("Options", facet::ControlSize::Regular);
    });
    session.Frame();
    CHECK(std::string(fits.text) == "Short");
    CHECK_FALSE(fits.truncated);
    CHECK(cut.truncated);
    CHECK(cut.width <= facet::Px(60.0f) + 0.5f);
    // A long label in front takes at most half the widget and is cut.
    CHECK(front.shown.truncated);
    CHECK(front.width <= total * facet::internal::kFrontLabelMaxShare + 1.0f);
    CHECK(front.width >= front.shown.width + gap - 1.0f);
    CHECK(none.width == 0.0f);
    CHECK(none.text == nullptr);
    CHECK(above.height > 0.0f);
}

TEST_CASE("A label in front takes the label column, or its text for a compact control that fits")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    facet::internal::FrontLabel shortColumn;
    facet::internal::FrontLabel longColumn;
    facet::internal::FrontLabel shortText;
    facet::internal::FrontLabel narrow;
    facet::internal::FrontLabelFit fitFree = facet::internal::FrontLabelFit::Column;
    facet::internal::FrontLabelFit fitSet = facet::internal::FrontLabelFit::Text;
    float wide = 0.0f;
    session.SetUi([&] {
        wide = facet::Px(600.0f);
        shortColumn = facet::internal::MeasureFrontLabel("Gain##a", facet::ControlSize::Regular, wide);
        longColumn = facet::internal::MeasureFrontLabel("A label far longer than the label column##b",
                                                        facet::ControlSize::Regular, wide);
        shortText = facet::internal::MeasureFrontLabel("Gain##c", facet::ControlSize::Regular, wide,
                                                       facet::internal::FrontLabelFit::Text);
        // Narrower than the column and the narrowest row control: the text width, as a settings row stacks.
        narrow = facet::internal::MeasureFrontLabel("Gain##d", facet::ControlSize::Regular, facet::Px(200.0f));
        const facet::internal::NextItemData none = facet::internal::TakeNextItemData();
        fitFree = facet::internal::CompactFrontLabelFit(0.0f, none);
        fitSet = facet::internal::CompactFrontLabelFit(facet::kFill, none);
    });
    session.Frame();
    const float column = std::round(facet::Px(facet::T().layout.labelColumn));
    // Short and long labels start their control at one x: the settings row's label column.
    CHECK(shortColumn.width == doctest::Approx(column));
    CHECK(longColumn.width == doctest::Approx(column));
    CHECK_FALSE(shortColumn.shown.truncated);
    CHECK(longColumn.shown.truncated);
    CHECK(longColumn.shown.width <= column - facet::Px(facet::T().spacing.sm) + 0.5f);
    // A compact control that fits its content keeps its label tight.
    CHECK(shortText.width < column);
    CHECK(shortText.width == doctest::Approx(shortText.shown.width + std::round(facet::Px(facet::T().spacing.sm))).epsilon(0.02));
    CHECK(narrow.width == doctest::Approx(shortText.width));
    CHECK(fitFree == facet::internal::FrontLabelFit::Text);
    CHECK(fitSet == facet::internal::FrontLabelFit::Column);
}

TEST_CASE("PushLabelColumn(Always) keeps the label column in a control narrower than a labelled row")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    using facet::internal::FrontLabel;
    using facet::internal::MeasureFrontLabel;
    FrontLabel before;
    FrontLabel narrow;
    FrontLabel tiny;
    FrontLabel wide;
    FrontLabel compact;
    FrontLabel nested;
    FrontLabel after;
    session.SetUi([&] {
        const facet::ControlSize size = facet::ControlSize::Regular;
        before = MeasureFrontLabel("Gain##a", size, facet::Px(200.0f));
        facet::PushLabelColumn(facet::LabelColumn::Always);
        narrow = MeasureFrontLabel("Gain##b", size, facet::Px(200.0f));
        tiny = MeasureFrontLabel("Gain##c", size, facet::Px(100.0f));
        wide = MeasureFrontLabel("Gain##d", size, facet::Px(600.0f));
        // A compact control that fits its content keeps its label at the text.
        compact = MeasureFrontLabel("Gain##e", size, facet::Px(200.0f), facet::internal::FrontLabelFit::Text);
        facet::PushLabelColumn(facet::LabelColumn::Auto);
        nested = MeasureFrontLabel("Gain##f", size, facet::Px(200.0f));
        facet::PopLabelColumn();
        facet::PopLabelColumn();
        after = MeasureFrontLabel("Gain##g", size, facet::Px(200.0f));
    });
    session.Frame();
    const float column = std::round(facet::Px(facet::T().layout.labelColumn));
    // Auto: 200 units is narrower than the column and the narrowest row control, so the text.
    CHECK(before.width < column);
    // Always: the column there too, so the control starts where the controls of wide rows start.
    CHECK(narrow.width == doctest::Approx(column));
    CHECK(wide.width == doctest::Approx(column));
    CHECK_FALSE(narrow.shown.truncated);
    // Narrower than the column itself, the control keeps one control height and the label is cut.
    CHECK(tiny.width == doctest::Approx(facet::Px(100.0f) - facet::ControlHeight(facet::ControlSize::Regular)));
    CHECK(compact.width == doctest::Approx(before.width));
    // The innermost push counts, and the rule ends with its pop.
    CHECK(nested.width == doctest::Approx(before.width));
    CHECK(after.width == doctest::Approx(before.width));
}

TEST_CASE("A narrow field under PushLabelColumn(Always) is drawn in its place in its first frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    bool always = false;
    bool show = false;
    float value = 0.4f;
    std::string text = "Name";
    session.SetUi([&] {
        if (!show)
            return;
        if (always)
            facet::PushLabelColumn(facet::LabelColumn::Always);
        facet::TextField("Title", &text, {.width = 200.0f});
        session.Track("field");
        facet::Slider("Gain", &value, 0.0f, 1.0f, {.width = 200.0f});
        session.Track("slider");
        if (always)
            facet::PopLabelColumn();
    });
    session.Frames(2);
    show = true;
    CHECK(session.FirstUnsettledFrame() == -1);
    const ImRect field = session.ItemRect("field");
    const std::uint64_t fitted = session.FrameHash(field);
    // The rule changes where the label ends and the control starts, at once and for good.
    always = true;
    CHECK(session.FirstUnsettledFrame() == -1);
    CHECK(session.ItemRect("field").GetWidth() == doctest::Approx(field.GetWidth()));
    CHECK(session.FrameHash(field) != fitted);
    always = false;
    CHECK(session.FirstUnsettledFrame() == -1);
    CHECK(session.FrameHash(field) == fitted);
}

TEST_CASE("Disabled pictures and colors share one opacity in every family")
{
    // The pickers' constant is the shared one, and it keeps the content visible but dimmer.
    static_assert(facet::internal::kColorDisabledOpacity == facet::internal::kDisabledPictureOpacity);
    CHECK(facet::internal::kDisabledPictureOpacity > 0.0f);
    CHECK(facet::internal::kDisabledPictureOpacity < 0.5f);
}

TEST_CASE("A drawn error message is reported to the next frame with its window and item")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    ImGuiID windowId = 0;
    std::size_t seen = 0;
    std::string text;
    ImGuiID item = 0;
    ImGuiID recordWindow = 0;
    float bottom = 0.0f;
    float top = 0.0f;
    bool report = true;
    session.SetUi([&] {
        windowId = ImGui::GetCurrentWindow()->ID;
        const auto previous = facet::internal::PreviousFrameFieldErrors();
        seen = previous.size();
        if (!previous.empty())
        {
            text = previous[0].text;
            item = previous[0].itemId;
            recordWindow = previous[0].windowId;
        }
        if (!report)
            return;
        top = ImGui::GetCursorScreenPos().y;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImRect control(at, ImVec2(at.x + 100.0f, at.y + 20.0f));
        bottom = facet::internal::DrawControlMessage(facet::internal::PickControlMessage("Required", nullptr),
                                                     ImVec2(control.Min.x, control.Max.y), control.GetWidth(), false, 42,
                                                     control);
        // Help text is not reported.
        facet::internal::DrawControlMessage(facet::internal::PickControlMessage(nullptr, "Help"),
                                            ImVec2(control.Min.x, bottom), control.GetWidth(), false, 43, control);
    });
    session.Frame();
    CHECK(seen == 0);
    CHECK(bottom > top + 20.0f);
    session.Frame();
    CHECK(seen == 1);
    CHECK(text == "Required");
    CHECK(item == 42);
    CHECK(recordWindow == windowId);
    // A frame without reports leaves nothing for the one after it.
    report = false;
    session.Frame();
    session.Frame();
    CHECK(seen == 0);
}

TEST_CASE("Controls submit nothing outside a frame")
{
    facet::test::Session session;
    REQUIRE(session.Ready());
    CHECK(facet::internal::ControlWindow() == nullptr);
    ImGuiWindow* inside = nullptr;
    session.SetUi([&] { inside = facet::internal::ControlWindow(); });
    session.Frame();
    CHECK(inside != nullptr);
}
