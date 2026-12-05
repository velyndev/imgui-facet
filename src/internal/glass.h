#pragma once

// Glass shapes beyond the rounded rectangle of DrawGlass (src/effects/blur_dx11.cpp).

#include <imgui.h>

namespace facet::internal
{

// Fills the triangle a, b, c with the glass material of a panel drawn before it in the same
// draw list and frame: the frame's blurred backdrop under the glass tint, so a part of a glass
// panel that sticks out of its rectangle (a popover's arrow) looks like the panel. Returns false
// without drawing when there is no blurred backdrop (GlassAvailable() is false); the caller then
// draws the opaque tint, like DrawGlassFallback.
bool FillGlassTriangle(ImDrawList* drawList, ImVec2 a, ImVec2 b, ImVec2 c);

// Maps the glass vertices of this frame among [vertexBegin, vertexEnd) of `drawList` onto the
// blurred backdrop again, after a motion moved them (a popup that scales as it opens or closes).
// Without it the blur under the moved glass would come from where the glass was drawn, not from
// where it shows, and slide while the motion runs.
void RemapGlassUVs(ImDrawList* drawList, int vertexBegin, int vertexEnd);

} // namespace facet::internal
