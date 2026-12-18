#pragma once

// Draw data snapshots, and moving or hiding what was drawn.
//
// A snapshot is a copy of what a window (or a stretch of one draw list) drew in a frame. The popup
// host keeps one per shown level (popup_host.cpp): Dear ImGui forgets a popup's content the frame
// it closes, so the host appends the copy of the last frame into a window of its own while the
// level fades out. A scroll area and a row of a stack keep one for the frame whose layout is not
// the one that stays (scroll.cpp, stack.cpp): the picture of the frame before stands in its
// place. A draw span marks a stretch of drawing so that a layout that learns the sizes of its
// items only after they are drawn can still put them where they belong in the same frame.
//
// What a snapshot keeps, and why it cannot dangle:
//   - Vertices and indices are copied into buffers the snapshot owns; nothing points into a draw
//     list. The buffers keep their capacity, so a level shown every frame copies without
//     allocating once warm, and a level whose content is larger than kPopupReplayMaxVertices
//     vertices or kPopupReplayMaxCommands commands keeps no snapshot (it closes without motion).
//   - Draw callbacks are left out (a callback acts on state of the frame it was recorded in).
//   - A texture owned by Dear ImGui (the font atlas, ImTextureRef::_TexData) is kept as a pointer
//     with its unique id and size; before every replay the snapshot checks that the texture is
//     still in the platform texture list, unchanged and not being destroyed. When it is not, the
//     replay stops (the level disappears at once) instead of drawing with stale coordinates.
//   - Any other texture id is a Direct3D 11 shader resource view (the convention of the Dear
//     ImGui DX11 renderer and of every Facet texture). The snapshot holds a reference on each
//     view it uses, so an image released by the application while the level fades stays alive
//     until the snapshot lets it go. Release drops the references (the host calls it when the
//     motion ends, on device invalidation, on scale or theme changes and at Shutdown).
//   - No font, window or draw list pointer is kept.

#include <cstdint>

#include <imgui.h>
#include <imgui_internal.h>

namespace facet::internal
{

inline constexpr int kPopupReplayMaxVertices = 1 << 17;
inline constexpr int kPopupReplayMaxCommands = 1024;
inline constexpr int kPopupReplayMaxTextures = 16;

class PopupSnapshot
{
public:
    PopupSnapshot() = default;
    ~PopupSnapshot();
    PopupSnapshot(const PopupSnapshot&) = delete;
    PopupSnapshot& operator=(const PopupSnapshot&) = delete;

    // Replaces the content with what `root` drew this frame from command `rootCommandStart` on,
    // followed by the draw lists of its visible child windows. Returns false (and holds nothing)
    // when the content is too large or a texture could not be referenced.
    bool Capture(ImGuiWindow* root, int rootCommandStart);
    // Replaces the content with what `drawList` holds from index `indexStart` on (its index buffer
    // as it stands now, the first command cut there). Child windows are not followed. Returns false
    // (and holds nothing) as Capture does.
    bool CaptureRange(const ImDrawList* drawList, int indexStart);

    // True while the snapshot holds content whose textures are all still valid.
    bool Valid() const;

    // Appends the content to `drawList`, moved by `translate` pixels, every clip rectangle (moved
    // the same way) intersected with `clip`.
    void Replay(ImDrawList* drawList, const ImVec4& clip, ImVec2 translate = ImVec2(0.0f, 0.0f)) const;

    // Drops the content and every texture reference; keeps the buffer capacity.
    void Clear();
    // Clear, and frees the buffers.
    void Release();

    int VertexCapacity() const { return vertices_.Capacity; }
    int TextureReferences() const { return viewCount_; }

private:
    struct Command
    {
        ImVec4 clip;
        ImTextureData* texData = nullptr;  // Dear ImGui's texture, or null for a view
        int texUniqueId = 0;
        int texWidth = 0;
        int texHeight = 0;
        std::uintptr_t view = 0;           // a shader resource view (referenced below)
        int vertexStart = 0;
        int vertexCount = 0;
        int indexStart = 0;
        int indexCount = 0;
    };

    bool CaptureList(const ImDrawList* list, int commandStart, int indexStart = 0);
    bool FinishCapture(bool ok);
    bool ReferenceView(std::uintptr_t view, std::uintptr_t* nextViews, int* nextCount);
    void SetViews(const std::uintptr_t* views, int count);

    ImVector<ImDrawVert> vertices_;
    ImVector<ImDrawIdx> indices_;
    ImVector<Command> commands_;
    std::uintptr_t views_[kPopupReplayMaxTextures] = {};
    int viewCount_ = 0;
    bool valid_ = false;
};

// Moves, scales and fades the vertices [vertexBegin, vertexEnd) of `drawList`: each position p
// becomes pivot + (p - pivot) * scale + translate, each alpha is multiplied by `alpha`. The clip
// rectangles of the commands [commandBegin, commandEnd) are transformed the same way and kept
// inside `clipBound`.
void PopupTransformVertices(ImDrawList* drawList, int vertexBegin, int vertexEnd, float alpha, float scale,
                            ImVec2 pivot, ImVec2 translate);
void PopupTransformClipRects(ImDrawList* drawList, int commandBegin, int commandEnd, float scale, ImVec2 pivot,
                             ImVec2 translate, const ImVec4& clipBound);

// Makes what `window` and its child windows (popups excepted) drew in this frame invisible: every
// vertex gets alpha 0. For a frame whose layout is not the one that stays and of which nothing
// was shown before (a new scroll area laid out without its gutter, a run of a new stack that
// cannot be moved to its place).
void HideWindowDrawing(ImGuiWindow* window);

// A stretch of what a window draws, marked before and after it is drawn: its vertices, the draw
// commands opened inside it and the child windows begun inside it.
struct DrawSpan
{
    ImGuiWindow* window = nullptr;
    int vertexBegin = 0;   // its vertices in the window's draw list: [vertexBegin, vertexEnd)
    int vertexEnd = 0;
    int indexBegin = 0;    // where its indices start
    int commandBegin = 0;  // the draw commands opened inside it: [commandBegin, commandEnd)
    int commandEnd = 0;
    ImVec4 clip = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);  // the clip rectangle it opened in
    int children = 0;      // the child windows begun inside it: [children, childrenEnd) of the window's
    int childrenEnd = 0;
    int splitCount = 0;    // the draw list's channel split when it opened
    int splitCurrent = 0;
    // False when the draw list's channel split is not the one the span opened in: its commands are
    // then spread over channels and cannot be found, so it can be hidden but not moved.
    bool movable = true;
};

// Opens a span at what `window` has drawn so far, and closes it at what it has drawn by then.
DrawSpan BeginDrawSpan(ImGuiWindow* window);
void EndDrawSpan(DrawSpan* span);
// Moves what a closed span drew by `delta` pixels: its vertices, the clip rectangles pushed inside
// it (kept within the clip rectangle it opened in), and the child windows begun inside it with
// everything they and their own child windows drew. What the items report (their rectangles,
// where the pointer hits them) stays where it was for this frame. Nothing for a span that is not
// movable.
void MoveDrawSpan(const DrawSpan& span, ImVec2 delta);
// Makes what a closed span drew invisible, its child windows included.
void HideDrawSpan(const DrawSpan& span);

// ---- Pictures kept for the next frame -----------------------------------------------------------
//
// A layout that learns only at the end of a frame that it is not the one that stays (a scroll area
// laid out without the gutter its content then needs, a row whose field took the room of an item
// that grew) does not show that frame: it hides what it drew and draws the picture of the frame
// before in its place, so the change appears one frame later and in one step. The pictures are
// taken every frame by the layouts that may need one, into a pool shared by all of them; a layout
// that finds no free slot, or draws more than a snapshot holds, shows its frame as it is.

struct FramePicture
{
    ImGuiID key = 0;
    const void* context = nullptr;  // the Dear ImGui context it was taken in
    int frame = -1;                 // the frame it shows: the one it was taken in, or the last it stood in for
    int stoodIn = -1;               // the last frame it stood in for, so it never stands in twice in a row
    ImVec2 pos = ImVec2(0.0f, 0.0f);     // where its owner stood when it was taken
    ImVec2 size = ImVec2(0.0f, 0.0f);    // and its size and scroll offset, for an owner that has them
    ImVec2 scroll = ImVec2(0.0f, 0.0f);
    PopupSnapshot snapshot;
};

inline constexpr int kFramePictures = 64;

// The picture kept under `key` in the current context, null without one.
FramePicture* FindFramePicture(ImGuiID key);
// The slot of `key`, or one whose picture is older than the frame before `frame`; null when every
// slot holds a picture the next frame may need.
FramePicture* TakeFramePicture(ImGuiID key, int frame);
// Whether `picture` can stand in for frame `frame`: it shows the frame before, did not stand in
// for it already, and its textures are all still valid.
bool FramePictureUsable(const FramePicture* picture, int frame);
// Drops what the picture holds and frees its slot.
void DropFramePicture(FramePicture* picture);
// Drops every picture with its texture references and frees the buffers: the device objects go,
// the scale or the theme changed, or the library shuts down (the scroll core's hooks call it).
void ReleaseFramePictures();

} // namespace facet::internal
