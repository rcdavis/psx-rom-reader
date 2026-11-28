#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include "psxrom/psxrom.h"
#include "mmd_preview.h"
#include "mmd_preview_widget.h"
#include "tim_preview.h"
#include "resource_entries.h"

#include <algorithm>
#include <cstdio>
#include <memory>

namespace
{

bool set_gl_attribute(SDL_GLAttr attribute, int value)
{
    if (SDL_GL_SetAttribute(attribute, value))
        return true;

    std::fprintf(stderr, "SDL_GL_SetAttribute failed: %s\n", SDL_GetError());
    return false;
}

void draw_resource_tree(const std::vector<ResourceEntry>& entries, const ResourceEntry*& selected)
{
    for (const ResourceEntry& entry : entries)
    {
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
        if (&entry == selected)
            flags |= ImGuiTreeNodeFlags_Selected;
        if (!entry.is_directory || entry.children.empty())
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

        const bool open = ImGui::TreeNodeEx(&entry, flags, "%s", entry.name.c_str());
        if ((ImGui::IsItemClicked() || ImGui::IsItemActivated()) && !ImGui::IsItemToggledOpen())
            selected = &entry;
        if (open && entry.is_directory && !entry.children.empty())
        {
            draw_resource_tree(entry.children, selected);
            ImGui::TreePop();
        }
    }
}

bool run_viewer(SDL_Window* window, const char* image_path, psxrom_disc* disc)
{
    std::vector<ResourceEntry> entries;
    const psxrom_result entries_result = disc != nullptr
        ? load_resource_entries(disc, entries) : PSXROM_OK;
    const ResourceEntry* selected_entry = nullptr;
    const ResourceEntry* inspected_entry = nullptr;
    ResourceDetails details;
    MmdPreview model;
    psxrom_result model_result = PSXROM_OK;
    bool model_open = false;
    float yaw = 0.4f, pitch = -0.15f, zoom = 1.0f;
    constexpr unsigned preview_size = 320;
    std::vector<uint8_t> pixels;
    GLuint texture = 0;
    glGenTextures(1, &texture);
    if (!texture)
    {
        std::fprintf(stderr, "Failed to create MMD preview texture\n");
        return false;
    }
    struct TextureGuard
    {
        GLuint id;
        ~TextureGuard() { glDeleteTextures(1, &id); }
    } texture_guard{texture};
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    bool model_dirty = false;
    TimPreview tim;
    psxrom_result tim_result = PSXROM_OK;
    bool tim_open = false;
    bool tim_dirty = false;
    int tim_palette = 0;
    float tim_zoom = 1.0f;
    GLuint tim_texture = 0;
    glGenTextures(1, &tim_texture);
    if (!tim_texture)
    {
        std::fprintf(stderr, "Failed to create TIM preview texture\n");
        return false;
    }
    struct TimTextureGuard
    {
        GLuint id;
        ~TimTextureGuard() { glDeleteTextures(1, &id); }
    } tim_texture_guard{tim_texture};
    glBindTexture(GL_TEXTURE_2D, tim_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    std::vector<uint8_t> tim_pixels;
    bool running = true;
    while (running)
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                 event.window.windowID == SDL_GetWindowID(window)))
            {
                running = false;
            }
        }

        if (!running)
            break;

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        ImGui::Begin("PSX ROM Reader");
        ImGui::TextUnformatted("SDL3 and Dear ImGui are ready.");
        ImGui::Text("Reader core: %s", psxrom_strerror(PSXROM_OK));
        if (disc != nullptr)
        {
            ImGui::Text("Image: %s", image_path);
            ImGui::Text("Sectors: %lu", static_cast<unsigned long>(psxrom_disc_sector_count(disc)));
            if (entries_result != PSXROM_OK)
                ImGui::Text("Failed to read disc entries: %s", psxrom_strerror(entries_result));
            else if (entries.empty())
                ImGui::TextUnformatted("The disc has no directory entries.");
            else
            {
                ImGui::TextUnformatted("Resources");
                if (ImGui::BeginChild("resources", ImVec2(0, 300), ImGuiChildFlags_Borders))
                    draw_resource_tree(entries, selected_entry);
                ImGui::EndChild();
                if (selected_entry != inspected_entry)
                {
                    details = selected_entry != nullptr && !selected_entry->is_directory
                        ? load_resource_details(disc, *selected_entry) : ResourceDetails{};
                    model_open = selected_entry && is_mmd_entry(*selected_entry);
                    model = {};
                    if (model_open)
                    {
                        model_result = load_mmd_preview(disc, *selected_entry, model);
                        yaw = 0.4f;
                        pitch = -0.15f;
                        zoom = 1.0f;
                        model_dirty = true;
                    }
                    tim_open = selected_entry && is_tim_entry(*selected_entry);
                    tim = {};
                    if (tim_open)
                    {
                        tim_result = load_tim_preview(disc, *selected_entry, tim);
                        tim_palette = 0;
                        tim_zoom = 1.0f;
                        tim_dirty = tim_result == PSXROM_OK;
                    }
                    inspected_entry = selected_entry;
                }
                ImGui::SeparatorText("File details");
                if (selected_entry != nullptr && !selected_entry->is_directory)
                {
                    ImGui::TextWrapped("Path: %s", selected_entry->path.c_str());
                    ImGui::Text("Size: %lu bytes", static_cast<unsigned long>(selected_entry->size));
                    ImGui::Text("Starting sector (LBA): %lu", static_cast<unsigned long>(selected_entry->lba));
                    if (details.type == ResourceDetailType::Tim)
                    {
                        ImGui::SeparatorText("TIM texture");
                        ImGui::Text("Dimensions: %lu x %lu pixels", static_cast<unsigned long>(details.width),
                                    static_cast<unsigned long>(details.height));
                        ImGui::Text("Color depth: %lu bits per pixel", static_cast<unsigned long>(details.bpp));
                        ImGui::Text("Image VRAM position: (%lu, %lu)", static_cast<unsigned long>(details.img_x),
                                    static_cast<unsigned long>(details.img_y));
                        if (details.has_clut)
                        {
                            ImGui::Text("Palettes: %lu (%lu colors each)", static_cast<unsigned long>(details.num_cluts),
                                        static_cast<unsigned long>(details.clut_w));
                            ImGui::Text("Palette VRAM position: (%lu, %lu)", static_cast<unsigned long>(details.clut_x),
                                        static_cast<unsigned long>(details.clut_y));
                        }
                        else
                            ImGui::TextUnformatted("Palettes: none");
                    }
                    else if (details.type == ResourceDetailType::Tmd || details.type == ResourceDetailType::Mmd)
                    {
                        ImGui::SeparatorText(details.type == ResourceDetailType::Mmd ? "MMD model" : "TMD model");
                        ImGui::Text("Objects: %zu", details.object_count);
                        ImGui::Text("Triangles: %zu", details.triangle_count);
                        if (details.type == ResourceDetailType::Mmd)
                            ImGui::TextUnformatted("Counts describe unposed geometry.");
                    }
                    else if (details.type == ResourceDetailType::Map)
                    {
                        ImGui::SeparatorText("Digimon World map");
                        ImGui::Text("Background grid: %lu x %lu tiles (%zu used)",
                                    static_cast<unsigned long>(details.map_tiles_w),
                                    static_cast<unsigned long>(details.map_tiles_h), details.map_used_tiles);
                        ImGui::Text("Camera origin: (%ld, %ld, %ld)",
                                    static_cast<long>(details.map_camera_origin[0]),
                                    static_cast<long>(details.map_camera_origin[1]),
                                    static_cast<long>(details.map_camera_origin[2]));
                        ImGui::Text("Camera target: (%ld, %ld, %ld)",
                                    static_cast<long>(details.map_camera_target[0]),
                                    static_cast<long>(details.map_camera_target[1]),
                                    static_cast<long>(details.map_camera_target[2]));
                        ImGui::Text("View distance: %lu", static_cast<unsigned long>(details.map_view_distance));
                        ImGui::Text("Embedded images: %zu", details.map_image_count);
                        ImGui::Text("Sprite objects: %u", static_cast<unsigned>(details.map_object_count));
                        ImGui::Text("Sprite instances: %u", static_cast<unsigned>(details.map_instance_count));
                        ImGui::Text("Digimon records: %u", static_cast<unsigned>(details.map_digimon_count));
                    }
                    else if (details.type == ResourceDetailType::Tfs)
                    {
                        ImGui::SeparatorText("Digimon World TFS background");
                        ImGui::Text("Recorded grid: %u x %u tiles", static_cast<unsigned>(details.tfs_width),
                                    static_cast<unsigned>(details.tfs_height));
                        ImGui::Text("Stored tiles: %zu (128 x 128 pixels each)", details.tfs_tile_count);
                        ImGui::Text("Palettes: %lu (256 colors each)",
                                    static_cast<unsigned long>(details.tfs_palette_count));
                    }
                    else if (details.type == ResourceDetailType::Vhb)
                    {
                        ImGui::SeparatorText("Digimon World VHB sound bank");
                        ImGui::Text("Layout: %s",
                                    details.vhb_indexed ? "indexed sector table" : "chunked container");
                        ImGui::Text("Chunks: %zu", details.vhb_chunk_count);
                        ImGui::Text("First chunk: %u programs, %u tones, %u samples",
                                    static_cast<unsigned>(details.vhb_program_count),
                                    static_cast<unsigned>(details.vhb_tone_count),
                                    static_cast<unsigned>(details.vhb_sample_count));
                        ImGui::Text("First chunk sample data: %zu bytes", details.vhb_body_size);
                        if (details.vhb_has_sequences)
                            ImGui::Text("First chunk sequences: %zu", details.vhb_sequence_count);
                    }
                    else if (details.type == ResourceDetailType::Error)
                        ImGui::Text("Failed to load resource details: %s", psxrom_strerror(details.error));
                    if (is_mmd_entry(*selected_entry) && ImGui::Button("Open MMD viewer"))
                        model_open = true;
                    if (is_tim_entry(*selected_entry) && ImGui::Button("Open TIM viewer"))
                        tim_open = true;
                }
                else
                    ImGui::TextUnformatted("Select a file to view its details.");
            }
        }
        else
            ImGui::TextUnformatted("Open an image using the command line to list its resources.");
        ImGui::End();

        if (model_open && selected_entry && is_mmd_entry(*selected_entry))
        {
            ImGui::SetNextWindowSize(ImVec2(480, 540), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("MMD viewer", &model_open))
            {
                ImGui::TextWrapped("%s", selected_entry->path.c_str());
                if (model_result != PSXROM_OK)
                    ImGui::Text("Failed to load model: %s", psxrom_strerror(model_result));
                else
                {
                    ImGui::TextUnformatted(model.posed ? "First animation pose" : "Unposed geometry");
                    if (!model.warning.empty())
                        ImGui::TextWrapped("%s", model.warning.c_str());
                    ImGui::TextUnformatted("Drag to rotate. Animations are not played.");
                    if (ImGui::SliderFloat("Zoom", &zoom, 0.5f, 3.0f))
                        model_dirty = true;
                    if (ImGui::Button("Reset view"))
                    {
                        yaw = 0.4f;
                        pitch = -0.15f;
                        zoom = 1.0f;
                        model_dirty = true;
                    }
                    if (model.triangles.empty())
                        ImGui::TextUnformatted("This model has no polygon triangles.");
                    else
                    {
                        if (model_dirty)
                        {
                            render_mmd_preview(model, yaw, pitch, zoom, preview_size, pixels);
                            glBindTexture(GL_TEXTURE_2D, texture);
                            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, preview_size, preview_size, 0,
                                         GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                            const GLenum error = glGetError();
                            if (error != GL_NO_ERROR)
                            {
                                std::fprintf(stderr, "Failed to upload MMD preview texture: OpenGL error 0x%x\n", error);
                                ImGui::End();
                                return false;
                            }
                            model_dirty = false;
                        }
                        const float side = std::max(1.0f, std::min(ImGui::GetContentRegionAvail().x,
                                                                  ImGui::GetContentRegionAvail().y));
                        if (draw_mmd_preview_image(static_cast<ImTextureID>(texture), side, yaw, pitch))
                            model_dirty = true;
                    }
                }
            }
            ImGui::End();
        }

        if (tim_open && selected_entry && is_tim_entry(*selected_entry))
        {
            ImGui::SetNextWindowSize(ImVec2(480, 540), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("TIM viewer", &tim_open))
            {
                ImGui::TextWrapped("%s", selected_entry->path.c_str());
                if (tim_result != PSXROM_OK)
                    ImGui::Text("Failed to load texture: %s", psxrom_strerror(tim_result));
                else
                {
                    ImGui::Text("%lu x %lu pixels, %lu bpp", static_cast<unsigned long>(tim.width),
                                static_cast<unsigned long>(tim.height), static_cast<unsigned long>(tim.bpp));
                    if (tim.palette_count > 1)
                    {
                        int max_palette = static_cast<int>(tim.palette_count) - 1;
                        if (ImGui::SliderInt("Palette", &tim_palette, 0, max_palette))
                            tim_dirty = true;
                    }
                    ImGui::SliderFloat("Zoom", &tim_zoom, 0.25f, 8.0f, "%.2fx");
                    if (tim_dirty)
                    {
                        tim_dirty = false;
                        const psxrom_result decoded =
                            decode_tim_preview(tim, static_cast<uint32_t>(tim_palette), tim_pixels);
                        if (decoded != PSXROM_OK)
                            tim_result = decoded;
                        else
                        {
                            glBindTexture(GL_TEXTURE_2D, tim_texture);
                            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(tim.width),
                                         static_cast<GLsizei>(tim.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                                         tim_pixels.data());
                            const GLenum error = glGetError();
                            if (error != GL_NO_ERROR)
                            {
                                std::fprintf(stderr, "Failed to upload TIM preview texture: OpenGL error 0x%x\n", error);
                                ImGui::End();
                                return false;
                            }
                        }
                    }
                    if (tim_result == PSXROM_OK)
                    {
                        if (ImGui::BeginChild("tim-image", ImVec2(0, 0), ImGuiChildFlags_Borders,
                                              ImGuiWindowFlags_HorizontalScrollbar))
                        {
                            const ImVec2 size(tim.width * tim_zoom, tim.height * tim_zoom);
                            const ImVec2 min = ImGui::GetCursorScreenPos();
                            ImGui::Dummy(size);
                            ImDrawList* draw_list = ImGui::GetWindowDrawList();
                            draw_list->AddRectFilled(min, ImVec2(min.x + size.x, min.y + size.y),
                                                     IM_COL32(60, 60, 64, 255));
                            draw_list->AddImage(static_cast<ImTextureID>(tim_texture), min,
                                                ImVec2(min.x + size.x, min.y + size.y));
                        }
                        ImGui::EndChild();
                    }
                }
            }
            ImGui::End();
        }

        ImGui::Render();

        int width = 0;
        int height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &width, &height))
        {
            std::fprintf(stderr, "SDL_GetWindowSizeInPixels failed: %s\n", SDL_GetError());
            return false;
        }
        glViewport(0, 0, width, height);
        glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!SDL_GL_SwapWindow(window))
        {
            std::fprintf(stderr, "SDL_GL_SwapWindow failed: %s\n", SDL_GetError());
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc > 2)
    {
        std::fprintf(stderr, "usage: %s [image]\n", argv[0]);
        return 1;
    }

    psxrom_disc* opened_disc = nullptr;
    if (argc == 2)
    {
        const psxrom_result result = psxrom_disc_open(argv[1], &opened_disc);
        if (result != PSXROM_OK)
        {
            std::fprintf(stderr, "Failed to open image '%s': %s\n", argv[1], psxrom_strerror(result));
            return 1;
        }
    }
    const std::unique_ptr<psxrom_disc, decltype(&psxrom_disc_close)> disc(opened_disc, psxrom_disc_close);

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    if (!set_gl_attribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) ||
        !set_gl_attribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
        !set_gl_attribute(SDL_GL_CONTEXT_MINOR_VERSION, 2) ||
        !set_gl_attribute(SDL_GL_DOUBLEBUFFER, 1))
    {
        SDL_Quit();
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "PSX ROM Reader", 1280, 800,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (window == nullptr)
    {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GLContext gl_context = SDL_GL_CreateContext(window);
    if (gl_context == nullptr)
    {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    if (!SDL_GL_MakeCurrent(window, gl_context))
    {
        std::fprintf(stderr, "SDL_GL_MakeCurrent failed: %s\n", SDL_GetError());
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    if (!SDL_GL_SetSwapInterval(1))
        std::fprintf(stderr, "Warning: could not enable vertical sync: %s\n", SDL_GetError());

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();

    if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_context))
    {
        std::fprintf(stderr, "ImGui SDL3 backend initialization failed\n");
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    if (!ImGui_ImplOpenGL3_Init("#version 150"))
    {
        std::fprintf(stderr, "ImGui OpenGL3 backend initialization failed\n");
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    const bool success = run_viewer(window, argc == 2 ? argv[1] : nullptr, disc.get());

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return success ? 0 : 1;
}
