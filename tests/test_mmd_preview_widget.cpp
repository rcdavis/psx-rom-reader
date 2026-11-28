#include "mmd_preview_widget.h"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; \
} } while (0)

int main()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800, 600);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* font_pixels = nullptr;
    int font_width = 0, font_height = 0;
    io.Fonts->GetTexDataAsRGBA32(&font_pixels, &font_width, &font_height);

    float yaw = 0, pitch = 0;
    ImVec2 preview_pos, window_pos;
    bool rotated = false;
    auto frame = [&]()
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(100, 100), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(400, 400), ImGuiCond_Once);
        ImGui::Begin("viewer");
        window_pos = ImGui::GetWindowPos();
        preview_pos = ImGui::GetCursorScreenPos();
        rotated = draw_mmd_preview_image(1, 200, yaw, pitch);
        ImGui::End();
        ImGui::Render();
    };

    frame();
    const ImVec2 original = window_pos;
    io.AddMousePosEvent(preview_pos.x + 100, preview_pos.y + 100);
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMousePosEvent(preview_pos.x + 220, preview_pos.y + 110);
    frame();
    CHECK(rotated && yaw != 0 && pitch != 0);
    CHECK(window_pos.x == original.x && window_pos.y == original.y);
    io.AddMouseButtonEvent(0, false);
    frame();
    frame();
    CHECK(window_pos.x == original.x && window_pos.y == original.y);

    io.AddMousePosEvent(original.x + 50, original.y + 10);
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMousePosEvent(original.x + 80, original.y + 30);
    frame();
    frame();
    CHECK(window_pos.x != original.x || window_pos.y != original.y);
    CHECK(!rotated);
    ImGui::DestroyContext();
    return 0;
}
