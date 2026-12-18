// Draw data snapshots for the popup host's close motion (popup_replay.h).

#include "internal/popup_replay.h"

#include <algorithm>
#include <cstring>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>

namespace facet::internal
{
namespace
{

ID3D11ShaderResourceView* AsView(std::uintptr_t view)
{
    return reinterpret_cast<ID3D11ShaderResourceView*>(view);
}

// True while Dear ImGui still lists `texture` with the id and size it had when it was recorded,
// and does not destroy it.
bool TextureStillValid(const ImTextureData* texture, int uniqueId, int width, int height)
{
    if (ImGui::GetCurrentContext() == nullptr)
        return false;
    const ImVector<ImTextureData*>& textures = ImGui::GetPlatformIO().Textures;
    for (const ImTextureData* candidate : textures)
    {
        if (candidate != texture)
            continue;
        if (candidate->UniqueID != uniqueId || candidate->Width != width || candidate->Height != height)
            return false;
        return candidate->Status == ImTextureStatus_OK || candidate->Status == ImTextureStatus_WantUpdates;
    }
    return false;
}

ImVec4 IntersectClip(const ImVec4& a, const ImVec4& b)
{
    return ImVec4(std::max(a.x, b.x), std::max(a.y, b.y), std::min(a.z, b.z), std::min(a.w, b.w));
}

} // namespace

PopupSnapshot::~PopupSnapshot()
{
    SetViews(nullptr, 0);
}

void PopupSnapshot::SetViews(const std::uintptr_t* views, int count)
{
    // Reference the new set before releasing the old one, so a view in both never drops to 0.
    for (int i = 0; i < count; ++i)
        AsView(views[i])->AddRef();
    for (int i = 0; i < viewCount_; ++i)
        AsView(views_[i])->Release();
    for (int i = 0; i < count; ++i)
        views_[i] = views[i];
    viewCount_ = count;
}

bool PopupSnapshot::ReferenceView(std::uintptr_t view, std::uintptr_t* nextViews, int* nextCount)
{
    for (int i = 0; i < *nextCount; ++i)
    {
        if (nextViews[i] == view)
            return true;
    }
    if (*nextCount >= kPopupReplayMaxTextures)
        return false;
    nextViews[(*nextCount)++] = view;
    return true;
}

bool PopupSnapshot::CaptureList(const ImDrawList* list, int commandStart, int indexStart)
{
    if (list == nullptr)
        return true;
    for (int c = std::max(0, commandStart); c < list->CmdBuffer.Size; ++c)
    {
        const ImDrawCmd& cmd = list->CmdBuffer[c];
        if (cmd.UserCallback != nullptr || cmd.ElemCount == 0)
            continue;
        const unsigned int indexEnd = cmd.IdxOffset + cmd.ElemCount;
        if (indexEnd > static_cast<unsigned int>(list->IdxBuffer.Size))
            return false;
        // The part of the command from `indexStart` on: whole triangles, as a span starts between two.
        const unsigned int indexBegin = std::max(cmd.IdxOffset, static_cast<unsigned int>(std::max(0, indexStart)));
        if (indexBegin >= indexEnd)
            continue;
        const unsigned int indexCount = indexEnd - indexBegin;
        if (commands_.Size >= kPopupReplayMaxCommands)
            return false;
        // The vertices this command uses: its indices are relative to VtxOffset and cover one
        // contiguous range, because the draw list adds the vertices of a command in order.
        unsigned int lo = 0xFFFFFFFFu;
        unsigned int hi = 0;
        for (unsigned int i = indexBegin; i < indexEnd; ++i)
        {
            const unsigned int index = list->IdxBuffer.Data[i];
            lo = std::min(lo, index);
            hi = std::max(hi, index);
        }
        const unsigned int vertexCount = hi - lo + 1;
        if (cmd.VtxOffset + hi >= static_cast<unsigned int>(list->VtxBuffer.Size) || vertexCount > 0xFFFFu ||
            vertices_.Size + static_cast<int>(vertexCount) > kPopupReplayMaxVertices)
            return false;

        Command out;
        out.clip = cmd.ClipRect;
        out.texData = cmd.TexRef._TexData;
        if (out.texData != nullptr)
        {
            out.texUniqueId = out.texData->UniqueID;
            out.texWidth = out.texData->Width;
            out.texHeight = out.texData->Height;
        }
        else
        {
            out.view = static_cast<std::uintptr_t>(cmd.TexRef._TexID);
            if (out.view == 0)
                continue;
        }
        out.vertexStart = vertices_.Size;
        out.vertexCount = static_cast<int>(vertexCount);
        out.indexStart = indices_.Size;
        out.indexCount = static_cast<int>(indexCount);

        const int vertexBase = vertices_.Size;
        vertices_.resize(vertexBase + static_cast<int>(vertexCount));
        std::memcpy(vertices_.Data + vertexBase, list->VtxBuffer.Data + cmd.VtxOffset + lo,
                    sizeof(ImDrawVert) * vertexCount);
        const int indexBase = indices_.Size;
        indices_.resize(indexBase + static_cast<int>(indexCount));
        for (unsigned int i = 0; i < indexCount; ++i)
            indices_.Data[indexBase + static_cast<int>(i)] = static_cast<ImDrawIdx>(list->IdxBuffer.Data[indexBegin + i] - lo);
        commands_.push_back(out);
    }
    return true;
}

bool PopupSnapshot::Capture(ImGuiWindow* root, int rootCommandStart)
{
    vertices_.resize(0);
    indices_.resize(0);
    commands_.resize(0);
    valid_ = false;
    if (root == nullptr)
    {
        Clear();
        return false;
    }

    bool ok = CaptureList(root->DrawList, rootCommandStart);
    // Visible child windows, in the order Dear ImGui renders them (depth first).
    ImGuiWindow* stack[32];
    int depth = 0;
    for (int i = root->DC.ChildWindows.Size - 1; ok && i >= 0 && depth < IM_COUNTOF(stack); --i)
        stack[depth++] = root->DC.ChildWindows[i];
    while (ok && depth > 0)
    {
        ImGuiWindow* child = stack[--depth];
        if (!child->Active || child->Hidden || (child->Flags & ImGuiWindowFlags_Popup) != 0)
            continue;
        ok = CaptureList(child->DrawList, 0);
        for (int i = child->DC.ChildWindows.Size - 1; ok && i >= 0 && depth < IM_COUNTOF(stack); --i)
            stack[depth++] = child->DC.ChildWindows[i];
    }

    return FinishCapture(ok);
}

bool PopupSnapshot::CaptureRange(const ImDrawList* drawList, int indexStart)
{
    vertices_.resize(0);
    indices_.resize(0);
    commands_.resize(0);
    valid_ = false;
    if (drawList == nullptr)
    {
        Clear();
        return false;
    }
    return FinishCapture(CaptureList(drawList, 0, indexStart));
}

bool PopupSnapshot::FinishCapture(bool ok)
{
    // Reference the views of this frame and let go of the ones no longer used.
    std::uintptr_t next[kPopupReplayMaxTextures] = {};
    int nextCount = 0;
    for (int c = 0; ok && c < commands_.Size; ++c)
    {
        if (commands_[c].view != 0)
            ok = ReferenceView(commands_[c].view, next, &nextCount);
    }
    if (!ok)
    {
        Clear();
        return false;
    }
    SetViews(next, nextCount);
    valid_ = true;
    return true;
}

bool PopupSnapshot::Valid() const
{
    if (!valid_)
        return false;
    for (const Command& cmd : commands_)
    {
        if (cmd.texData != nullptr && !TextureStillValid(cmd.texData, cmd.texUniqueId, cmd.texWidth, cmd.texHeight))
            return false;
    }
    return true;
}

void PopupSnapshot::Replay(ImDrawList* drawList, const ImVec4& clip, ImVec2 translate) const
{
    if (drawList == nullptr || !valid_)
        return;
    const bool moved = translate.x != 0.0f || translate.y != 0.0f;
    for (const Command& cmd : commands_)
    {
        const ImVec4 own(cmd.clip.x + translate.x, cmd.clip.y + translate.y, cmd.clip.z + translate.x,
                         cmd.clip.w + translate.y);
        const ImVec4 rect = IntersectClip(own, clip);
        if (rect.z <= rect.x || rect.w <= rect.y)
            continue;
        drawList->PushClipRect(ImVec2(rect.x, rect.y), ImVec2(rect.z, rect.w), false);
        ImTextureRef texture;
        if (cmd.texData != nullptr)
            texture._TexData = cmd.texData;
        else
            texture._TexID = static_cast<ImTextureID>(cmd.view);
        drawList->PushTexture(texture);
        drawList->PrimReserve(cmd.indexCount, cmd.vertexCount);
        const unsigned int base = drawList->_VtxCurrentIdx;
        std::memcpy(drawList->_VtxWritePtr, vertices_.Data + cmd.vertexStart, sizeof(ImDrawVert) * static_cast<size_t>(cmd.vertexCount));
        if (moved)
        {
            for (int i = 0; i < cmd.vertexCount; ++i)
            {
                drawList->_VtxWritePtr[i].pos.x += translate.x;
                drawList->_VtxWritePtr[i].pos.y += translate.y;
            }
        }
        drawList->_VtxWritePtr += cmd.vertexCount;
        for (int i = 0; i < cmd.indexCount; ++i)
            drawList->_IdxWritePtr[i] = static_cast<ImDrawIdx>(base + indices_.Data[cmd.indexStart + i]);
        drawList->_IdxWritePtr += cmd.indexCount;
        drawList->_VtxCurrentIdx += static_cast<unsigned int>(cmd.vertexCount);
        drawList->PopTexture();
        drawList->PopClipRect();
    }
}

void PopupSnapshot::Clear()
{
    vertices_.resize(0);
    indices_.resize(0);
    commands_.resize(0);
    SetViews(nullptr, 0);
    valid_ = false;
}

void PopupSnapshot::Release()
{
    Clear();
    vertices_.clear();
    indices_.clear();
    commands_.clear();
}

void PopupTransformVertices(ImDrawList* drawList, int vertexBegin, int vertexEnd, float alpha, float scale,
                            ImVec2 pivot, ImVec2 translate)
{
    if (drawList == nullptr)
        return;
    vertexBegin = std::max(0, vertexBegin);
    vertexEnd = std::min(vertexEnd, drawList->VtxBuffer.Size);
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    const bool move = scale != 1.0f || translate.x != 0.0f || translate.y != 0.0f;
    for (int i = vertexBegin; i < vertexEnd; ++i)
    {
        ImDrawVert& v = drawList->VtxBuffer.Data[i];
        if (move)
        {
            v.pos.x = pivot.x + (v.pos.x - pivot.x) * scale + translate.x;
            v.pos.y = pivot.y + (v.pos.y - pivot.y) * scale + translate.y;
        }
        if (alpha < 1.0f)
        {
            const ImU32 a = (v.col >> IM_COL32_A_SHIFT) & 0xFFu;
            const ImU32 scaled = static_cast<ImU32>(static_cast<float>(a) * alpha + 0.5f);
            v.col = (v.col & ~IM_COL32_A_MASK) | (scaled << IM_COL32_A_SHIFT);
        }
    }
}

void PopupTransformClipRects(ImDrawList* drawList, int commandBegin, int commandEnd, float scale, ImVec2 pivot,
                             ImVec2 translate, const ImVec4& clipBound)
{
    if (drawList == nullptr)
        return;
    commandBegin = std::max(0, commandBegin);
    commandEnd = std::min(commandEnd, drawList->CmdBuffer.Size);
    for (int c = commandBegin; c < commandEnd; ++c)
    {
        ImVec4& r = drawList->CmdBuffer.Data[c].ClipRect;
        const ImVec4 moved(pivot.x + (r.x - pivot.x) * scale + translate.x, pivot.y + (r.y - pivot.y) * scale + translate.y,
                           pivot.x + (r.z - pivot.x) * scale + translate.x, pivot.y + (r.w - pivot.y) * scale + translate.y);
        r = IntersectClip(moved, clipBound);
        if (r.z < r.x)
            r.z = r.x;
        if (r.w < r.y)
            r.w = r.y;
    }
}

void HideWindowDrawing(ImGuiWindow* window)
{
    if (window == nullptr)
        return;
    ImGuiWindow* stack[32];
    int depth = 0;
    stack[depth++] = window;
    while (depth > 0)
    {
        ImGuiWindow* current = stack[--depth];
        PopupTransformVertices(current->DrawList, 0, current->DrawList->VtxBuffer.Size, 0.0f, 1.0f, ImVec2(0.0f, 0.0f),
                               ImVec2(0.0f, 0.0f));
        for (int i = 0; i < current->DC.ChildWindows.Size && depth < IM_COUNTOF(stack); ++i)
        {
            ImGuiWindow* child = current->DC.ChildWindows[i];
            if (child->Active && (child->Flags & ImGuiWindowFlags_Popup) == 0)
                stack[depth++] = child;
        }
    }
}

namespace
{

// Moves everything `window` and its child windows (popups excepted) drew by `delta`, the clip
// rectangles included, which stay within `bound`.
void MoveWindowDrawing(ImGuiWindow* window, ImVec2 delta, const ImVec4& bound)
{
    ImGuiWindow* stack[32];
    int depth = 0;
    stack[depth++] = window;
    while (depth > 0)
    {
        ImGuiWindow* current = stack[--depth];
        ImDrawList* list = current->DrawList;
        PopupTransformVertices(list, 0, list->VtxBuffer.Size, 1.0f, 1.0f, ImVec2(0.0f, 0.0f), delta);
        PopupTransformClipRects(list, 0, list->CmdBuffer.Size, 1.0f, ImVec2(0.0f, 0.0f), delta, bound);
        for (int i = 0; i < current->DC.ChildWindows.Size && depth < IM_COUNTOF(stack); ++i)
        {
            ImGuiWindow* child = current->DC.ChildWindows[i];
            if (child->Active && (child->Flags & ImGuiWindowFlags_Popup) == 0)
                stack[depth++] = child;
        }
    }
}

} // namespace

DrawSpan BeginDrawSpan(ImGuiWindow* window)
{
    DrawSpan span;
    span.window = window;
    if (window == nullptr)
        return span;
    const ImDrawList* list = window->DrawList;
    span.vertexBegin = list->VtxBuffer.Size;
    span.vertexEnd = span.vertexBegin;
    span.indexBegin = list->IdxBuffer.Size;
    // A command without elements is reused for the next clip rectangle: it counts as opened here.
    span.commandBegin =
        list->CmdBuffer.Size > 0 && list->CmdBuffer.back().ElemCount == 0 ? list->CmdBuffer.Size - 1 : list->CmdBuffer.Size;
    span.commandEnd = span.commandBegin;
    span.clip = list->_CmdHeader.ClipRect;
    span.children = window->DC.ChildWindows.Size;
    span.childrenEnd = span.children;
    span.splitCount = list->_Splitter._Count;
    span.splitCurrent = list->_Splitter._Current;
    return span;
}

void EndDrawSpan(DrawSpan* span)
{
    if (span == nullptr || span->window == nullptr)
        return;
    const ImDrawList* list = span->window->DrawList;
    span->vertexEnd = list->VtxBuffer.Size;
    span->commandEnd = list->CmdBuffer.Size;
    span->childrenEnd = span->window->DC.ChildWindows.Size;
    span->movable = list->_Splitter._Count == span->splitCount && list->_Splitter._Current == span->splitCurrent;
}

void MoveDrawSpan(const DrawSpan& span, ImVec2 delta)
{
    if (span.window == nullptr || !span.movable || (delta.x == 0.0f && delta.y == 0.0f))
        return;
    ImDrawList* list = span.window->DrawList;
    PopupTransformVertices(list, span.vertexBegin, span.vertexEnd, 1.0f, 1.0f, ImVec2(0.0f, 0.0f), delta);
    const int end = std::min(span.commandEnd, list->CmdBuffer.Size);
    for (int i = std::max(0, span.commandBegin); i < end; ++i)
    {
        ImVec4& clip = list->CmdBuffer.Data[i].ClipRect;
        if (std::memcmp(&clip, &span.clip, sizeof(ImVec4)) == 0)
            continue;  // the clip rectangle around the span, which stays
        clip.x = std::max(clip.x + delta.x, span.clip.x);
        clip.y = std::max(clip.y + delta.y, span.clip.y);
        clip.z = std::max(clip.x, std::min(clip.z + delta.x, span.clip.z));
        clip.w = std::max(clip.y, std::min(clip.w + delta.y, span.clip.w));
    }
    const int children = std::min(span.childrenEnd, span.window->DC.ChildWindows.Size);
    for (int i = std::max(0, span.children); i < children; ++i)
    {
        ImGuiWindow* child = span.window->DC.ChildWindows[i];
        if (child->Active && (child->Flags & ImGuiWindowFlags_Popup) == 0)
            MoveWindowDrawing(child, delta, span.clip);
    }
}

void HideDrawSpan(const DrawSpan& span)
{
    if (span.window == nullptr)
        return;
    PopupTransformVertices(span.window->DrawList, span.vertexBegin, span.vertexEnd, 0.0f, 1.0f, ImVec2(0.0f, 0.0f),
                           ImVec2(0.0f, 0.0f));
    const int children = std::min(span.childrenEnd, span.window->DC.ChildWindows.Size);
    for (int i = std::max(0, span.children); i < children; ++i)
        HideWindowDrawing(span.window->DC.ChildWindows[i]);
}

namespace
{

FramePicture* FramePictures()
{
    static FramePicture pictures[kFramePictures];
    return pictures;
}

} // namespace

FramePicture* FindFramePicture(ImGuiID key)
{
    const void* context = ImGui::GetCurrentContext();
    FramePicture* pictures = FramePictures();
    for (int i = 0; i < kFramePictures; ++i)
        if (pictures[i].key == key && pictures[i].context == context && key != 0)
            return &pictures[i];
    return nullptr;
}

FramePicture* TakeFramePicture(ImGuiID key, int frame)
{
    if (key == 0)
        return nullptr;
    if (FramePicture* own = FindFramePicture(key))
        return own;
    const void* context = ImGui::GetCurrentContext();
    FramePicture* pictures = FramePictures();
    for (int i = 0; i < kFramePictures; ++i)
    {
        FramePicture& picture = pictures[i];
        // A picture of another context counts as old: its frame numbers mean nothing here.
        if (picture.key != 0 && picture.context == context && picture.frame >= frame - 1)
            continue;
        picture.snapshot.Clear();
        picture.key = key;
        picture.context = context;
        picture.frame = -1;
        picture.stoodIn = -1;
        return &picture;
    }
    return nullptr;
}

bool FramePictureUsable(const FramePicture* picture, int frame)
{
    return picture != nullptr && picture->frame == frame - 1 && picture->stoodIn != frame - 1 && picture->snapshot.Valid();
}

void DropFramePicture(FramePicture* picture)
{
    if (picture == nullptr)
        return;
    picture->snapshot.Clear();
    picture->key = 0;
    picture->frame = -1;
    picture->stoodIn = -1;
}

void ReleaseFramePictures()
{
    FramePicture* pictures = FramePictures();
    for (int i = 0; i < kFramePictures; ++i)
    {
        pictures[i].snapshot.Release();
        pictures[i].key = 0;
        pictures[i].frame = -1;
        pictures[i].stoodIn = -1;
    }
}

} // namespace facet::internal
