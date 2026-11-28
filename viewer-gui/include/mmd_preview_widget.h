#pragma once

#include <imgui.h>

inline bool draw_mmd_preview_image(ImTextureID texture, float side, float& yaw, float& pitch)
{
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("model-preview", ImVec2(side, side));
    ImGui::GetWindowDrawList()->AddImage(texture, min, ImVec2(min.x + side, min.y + side));
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
    {
        const ImVec2 delta = ImGui::GetIO().MouseDelta;
        yaw += delta.x * 0.01f;
        pitch += delta.y * 0.01f;
        return true;
    }
    return false;
}
