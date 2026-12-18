// AppFrameWindowMessage (facet/widgets/containers.h): the window messages of a Win32 host answered
// from the app frame of the last frame: the hit test as the system's codes, the maximize button's
// non-client presses, the cursor over it and the size limits.

#include <cmath>
#include <cstdint>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <facet/facet.h>

#include "support/session.h"

namespace
{

// A hidden host window without a frame of its own: its client area is the session's display.
struct HostWindow
{
    HWND hwnd = nullptr;

    HostWindow(int width, int height)
    {
        hwnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 120, 90, width, height, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    }
    ~HostWindow()
    {
        if (hwnd != nullptr)
            DestroyWindow(hwnd);
    }
    HostWindow(const HostWindow&) = delete;
    HostWindow& operator=(const HostWindow&) = delete;

    // The lParam of a non-client mouse message for a point of the client area: screen pixels.
    LPARAM At(ImVec2 client) const
    {
        POINT point = {static_cast<LONG>(client.x), static_cast<LONG>(client.y)};
        ClientToScreen(hwnd, &point);
        return MAKELPARAM(point.x, point.y);
    }
};

// An app frame with a title bar that has the window buttons, and content.
struct FrameProbe
{
    ImRect bar;
    facet::WindowButton pressed = facet::WindowButton::None;

    void Draw(facet::test::Session& session)
    {
        if (!facet::BeginAppFrame("app", {.minSize = {640.0f, 400.0f}, .maxSize = {0.0f, 1000.0f}}))
            return;
        facet::BeginTitleBar("Editor", {.windowButtons = true});
        facet::EndTitleBar();
        bar = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        if (facet::TitleBarButtonPressed() != facet::WindowButton::None)
            pressed = facet::TitleBarButtonPressed();
        ImGui::Button("content");
        session.Track("content");
        facet::EndAppFrame();
    }

    // The center of window button `index`: 0 minimize, 1 maximize, 2 close.
    ImVec2 Button(int index) const
    {
        const float h = facet::ControlHeight(facet::ControlSize::Regular);
        const float gap = facet::Px(facet::T().spacing.xs);
        const float inset = (bar.GetHeight() - h) * 0.5f;
        const float left = bar.Max.x - inset - h * 3.0f - gap * 2.0f;
        return ImVec2(left + h * (static_cast<float>(index) + 0.5f) + gap * static_cast<float>(index), bar.GetCenter().y);
    }
};

} // namespace

TEST_CASE("AppFrameWindowMessage answers the hit test with the system's codes")
{
    facet::test::Session session({.window = false});
    REQUIRE(session.Ready());
    HostWindow host(800, 600);
    REQUIRE(host.hwnd != nullptr);
    FrameProbe probe;
    session.SetUi([&] { probe.Draw(session); });
    session.Frames(3);

    const auto hit = [&](ImVec2 client) {
        std::intptr_t result = -1;
        CHECK(facet::AppFrameWindowMessage(host.hwnd, WM_NCHITTEST, 0, host.At(client), &result));
        return result;
    };
    CHECK(hit(ImVec2(1.0f, 300.0f)) == HTLEFT);
    CHECK(hit(ImVec2(799.0f, 300.0f)) == HTRIGHT);
    CHECK(hit(ImVec2(300.0f, 1.0f)) == HTTOP);
    CHECK(hit(ImVec2(300.0f, 599.0f)) == HTBOTTOM);
    CHECK(hit(ImVec2(1.0f, 1.0f)) == HTTOPLEFT);
    CHECK(hit(ImVec2(799.0f, 1.0f)) == HTTOPRIGHT);
    CHECK(hit(ImVec2(1.0f, 599.0f)) == HTBOTTOMLEFT);
    CHECK(hit(ImVec2(799.0f, 599.0f)) == HTBOTTOMRIGHT);
    CHECK(hit(ImVec2(200.0f, probe.bar.GetCenter().y)) == HTCAPTION);
    // Only the maximize button is the system's; minimize and close take ordinary clicks.
    CHECK(hit(probe.Button(0)) == HTCLIENT);
    CHECK(hit(probe.Button(1)) == HTMAXBUTTON);
    CHECK(hit(probe.Button(2)) == HTCLIENT);
    CHECK(hit(session.ItemCenter("content")) == HTCLIENT);
    // A null result is allowed.
    CHECK(facet::AppFrameWindowMessage(host.hwnd, WM_NCHITTEST, 0, host.At(ImVec2(1.0f, 300.0f)), nullptr));
}

TEST_CASE("AppFrameWindowMessage passes a press on the maximize button to Dear ImGui")
{
    facet::test::Session session({.window = false});
    REQUIRE(session.Ready());
    HostWindow host(800, 600);
    REQUIRE(host.hwnd != nullptr);
    FrameProbe probe;
    session.SetUi([&] { probe.Draw(session); });
    session.Frames(3);

    // The backend of Dear ImGui reports the non-client mouse position; the buttons come from here.
    const ImVec2 maximize = probe.Button(1);
    session.MouseMove(maximize);
    std::intptr_t result = 7;
    CHECK(facet::AppFrameWindowMessage(host.hwnd, WM_NCLBUTTONDOWN, HTMAXBUTTON, host.At(maximize), &result));
    CHECK(result == 0);
    session.Frames(2);
    CHECK(probe.pressed == facet::WindowButton::None);  // pressed, not released yet
    result = 7;
    CHECK(facet::AppFrameWindowMessage(host.hwnd, WM_NCLBUTTONUP, HTMAXBUTTON, host.At(maximize), &result));
    CHECK(result == 0);
    session.Frames(2);
    CHECK(probe.pressed == facet::WindowButton::Maximize);

    // The buttons over every other part of the frame stay the host's.
    CHECK_FALSE(facet::AppFrameWindowMessage(host.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, host.At(maximize), &result));
    CHECK_FALSE(facet::AppFrameWindowMessage(host.hwnd, WM_NCLBUTTONUP, HTLEFT, host.At(maximize), &result));
}

TEST_CASE("AppFrameWindowMessage sets the cursor over the maximize button and the size limits")
{
    facet::test::Session session({.window = false});
    REQUIRE(session.Ready());
    HostWindow host(800, 600);
    REQUIRE(host.hwnd != nullptr);
    FrameProbe probe;
    session.SetUi([&] { probe.Draw(session); });
    session.Frames(3);
    const LPARAM overMaximize = MAKELPARAM(HTMAXBUTTON, WM_MOUSEMOVE);
    const LPARAM overClient = MAKELPARAM(HTCLIENT, WM_MOUSEMOVE);
    const WPARAM window = reinterpret_cast<WPARAM>(host.hwnd);

    std::intptr_t result = 0;
    CHECK(facet::AppFrameWindowMessage(host.hwnd, WM_SETCURSOR, window, overMaximize, &result));
    CHECK(result == 1);
    // The client area is the backend's, and a host that sets its own cursors keeps them.
    CHECK_FALSE(facet::AppFrameWindowMessage(host.hwnd, WM_SETCURSOR, window, overClient, &result));
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    CHECK_FALSE(facet::AppFrameWindowMessage(host.hwnd, WM_SETCURSOR, window, overMaximize, &result));
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;

    // The limits the frame set, in pixels; a limit it left open keeps the system's value.
    MINMAXINFO info = {};
    info.ptMinTrackSize = {10, 10};
    info.ptMaxTrackSize = {5000, 5000};
    CHECK(facet::AppFrameWindowMessage(host.hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info), &result));
    CHECK(result == 0);
    CHECK(info.ptMinTrackSize.x == static_cast<LONG>(std::ceil(facet::Px(640.0f))));
    CHECK(info.ptMinTrackSize.y == static_cast<LONG>(std::ceil(facet::Px(400.0f))));
    CHECK(info.ptMaxTrackSize.x == 5000);
    CHECK(info.ptMaxTrackSize.y == static_cast<LONG>(std::floor(facet::Px(1000.0f))));

    // Other messages, a null window and a missing context are left alone.
    CHECK_FALSE(facet::AppFrameWindowMessage(host.hwnd, WM_PAINT, 0, 0, &result));
    CHECK_FALSE(facet::AppFrameWindowMessage(nullptr, WM_NCHITTEST, 0, host.At(ImVec2(1.0f, 300.0f)), &result));
}

TEST_CASE("AppFrameWindowMessage leaves the size limits alone when the frame sets none")
{
    facet::test::Session session({.window = false});
    REQUIRE(session.Ready());
    HostWindow host(800, 600);
    REQUIRE(host.hwnd != nullptr);
    session.SetUi([&] {
        if (facet::BeginAppFrame("app"))
            facet::EndAppFrame();
    });
    session.Frames(3);
    MINMAXINFO info = {};
    info.ptMinTrackSize = {10, 10};
    std::intptr_t result = 0;
    CHECK_FALSE(facet::AppFrameWindowMessage(host.hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info), &result));
    CHECK(info.ptMinTrackSize.x == 10);
}
