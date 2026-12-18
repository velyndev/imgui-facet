// AppFrameWindowMessage (containers.h): the window messages of a Win32 host that an app frame
// answers, in one call for the host's window procedure.
//
// The hit test goes to AppFrameHitTest and comes back as the system's HT code. Only the maximize
// button is given to the system (HTMAXBUTTON, which shows the snap layouts over it); the minimize
// and close buttons stay client area and take ordinary clicks. Over HTMAXBUTTON the system sends
// non-client messages. The Win32 backend of Dear ImGui turns the non-client mouse moves into mouse
// positions but neither the buttons nor the cursor, so both are handled here: the button goes to
// Dear ImGui as the left mouse button, and the cursor is the one Dear ImGui asked for in the last
// frame, as it is over every other drawn control.

#include "facet/widgets/containers.h"

#include <cmath>

#include <windows.h>

#include <imgui.h>

namespace facet
{
namespace
{

// The point of a WM_NCHITTEST (screen pixels in lParam) in main viewport coordinates.
ImVec2 ViewportPoint(HWND window, LPARAM lParam)
{
    POINT point = {static_cast<int>(static_cast<short>(LOWORD(lParam))), static_cast<int>(static_cast<short>(HIWORD(lParam)))};
    ScreenToClient(window, &point);
    // The main viewport starts at the client origin; with platform windows its position is that
    // origin on the screen.
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    return ImVec2(origin.x + static_cast<float>(point.x), origin.y + static_cast<float>(point.y));
}

LRESULT HitCode(FrameHit hit)
{
    switch (hit)
    {
    case FrameHit::Caption:
        return HTCAPTION;
    case FrameHit::Left:
        return HTLEFT;
    case FrameHit::Right:
        return HTRIGHT;
    case FrameHit::Top:
        return HTTOP;
    case FrameHit::Bottom:
        return HTBOTTOM;
    case FrameHit::TopLeft:
        return HTTOPLEFT;
    case FrameHit::TopRight:
        return HTTOPRIGHT;
    case FrameHit::BottomLeft:
        return HTBOTTOMLEFT;
    case FrameHit::BottomRight:
        return HTBOTTOMRIGHT;
    case FrameHit::MaximizeButton:
        return HTMAXBUTTON;
    case FrameHit::MinimizeButton:
    case FrameHit::CloseButton:
    case FrameHit::Client:
        break;
    }
    return HTCLIENT;
}

// The system cursor for a Dear ImGui cursor, as the Win32 backend of Dear ImGui picks it.
LPCTSTR SystemCursor(ImGuiMouseCursor cursor)
{
    switch (cursor)
    {
    case ImGuiMouseCursor_TextInput:
        return IDC_IBEAM;
    case ImGuiMouseCursor_ResizeAll:
        return IDC_SIZEALL;
    case ImGuiMouseCursor_ResizeEW:
        return IDC_SIZEWE;
    case ImGuiMouseCursor_ResizeNS:
        return IDC_SIZENS;
    case ImGuiMouseCursor_ResizeNESW:
        return IDC_SIZENESW;
    case ImGuiMouseCursor_ResizeNWSE:
        return IDC_SIZENWSE;
    case ImGuiMouseCursor_Hand:
        return IDC_HAND;
    case ImGuiMouseCursor_Wait:
        return IDC_WAIT;
    case ImGuiMouseCursor_Progress:
        return IDC_APPSTARTING;
    case ImGuiMouseCursor_NotAllowed:
        return IDC_NO;
    default:
        return IDC_ARROW;
    }
}

// Writes the frame's size limits into the tracking sizes. The limits are sizes of the client
// area; the window's own frame, where it has one, comes on top.
bool WriteSizeLimits(HWND window, MINMAXINFO* info)
{
    const ImVec2 least = AppFrameMinSize();
    const ImVec2 most = AppFrameMaxSize();
    if (info == nullptr || (least.x <= 0.0f && least.y <= 0.0f && most.x <= 0.0f && most.y <= 0.0f))
        return false;
    RECT outer = {};
    RECT client = {};
    GetWindowRect(window, &outer);
    GetClientRect(window, &client);
    const long frameX = (outer.right - outer.left) - (client.right - client.left);
    const long frameY = (outer.bottom - outer.top) - (client.bottom - client.top);
    if (least.x > 0.0f)
        info->ptMinTrackSize.x = static_cast<long>(std::ceil(least.x)) + frameX;
    if (least.y > 0.0f)
        info->ptMinTrackSize.y = static_cast<long>(std::ceil(least.y)) + frameY;
    if (most.x > 0.0f)
        info->ptMaxTrackSize.x = static_cast<long>(std::floor(most.x)) + frameX;
    if (most.y > 0.0f)
        info->ptMaxTrackSize.y = static_cast<long>(std::floor(most.y)) + frameY;
    return true;
}

} // namespace

bool AppFrameWindowMessage(void* window, unsigned int message, std::uintptr_t wParam, std::intptr_t lParam,
                           std::intptr_t* result)
{
    if (ImGui::GetCurrentContext() == nullptr || window == nullptr)
        return false;
    const HWND hwnd = static_cast<HWND>(window);
    std::intptr_t unused = 0;
    std::intptr_t& answer = result != nullptr ? *result : unused;
    switch (message)
    {
    case WM_NCHITTEST:
        answer = static_cast<std::intptr_t>(HitCode(AppFrameHitTest(ViewportPoint(hwnd, static_cast<LPARAM>(lParam)))));
        return true;

    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
    case WM_NCLBUTTONUP:
        if (wParam != HTMAXBUTTON)
            return false;
        // A double click counts as a second press, as it does in the client area.
        ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, message != WM_NCLBUTTONUP);
        answer = 0;
        return true;

    case WM_SETCURSOR:
    {
        const ImGuiIO& io = ImGui::GetIO();
        if (LOWORD(static_cast<LPARAM>(lParam)) != HTMAXBUTTON || (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) != 0)
            return false;
        const ImGuiMouseCursor cursor = ImGui::GetMouseCursor();
        if (io.MouseDrawCursor || cursor == ImGuiMouseCursor_None)
            SetCursor(nullptr);
        else
            SetCursor(LoadCursor(nullptr, SystemCursor(cursor)));
        answer = 1;
        return true;
    }

    case WM_GETMINMAXINFO:
        if (!WriteSizeLimits(hwnd, reinterpret_cast<MINMAXINFO*>(lParam)))
            return false;
        answer = 0;
        return true;

    default:
        return false;
    }
}

} // namespace facet
