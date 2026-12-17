#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/interfaces/catch_interfaces_capture.hpp>

#include <imgui_internal.h>

#include <Slic3r/Domain/Color.hpp>
#include <Slic3r/App/Yoga/Item.hpp>
#include <Slic3r/App/Yoga/RootItem.hpp>
#include <Slic3r/App/Yoga/AbstractTheme.hpp>

/** @brief Theme returning a single fixed color. */
struct TestTheme : public Slic3r::App::Platform::AbstractTheme
{
    const Slic3r::Domain::ColorRGBA&
    color(Slic3r::App::Platform::Color, Slic3r::App::Platform::ColorGroup) const override
    {
        return m_color;
    }

    const ImColor&
    color_imgui(Slic3r::App::Platform::Color, Slic3r::App::Platform::ColorGroup) const override
    {
        return m_color_imgui;
    }

    float transparent_window_alpha() const override
    {
        return 1.f;
    }

    Slic3r::Domain::ColorRGBA m_color{Slic3r::Domain::ColorRGBA::BLACK()};
    ImColor m_color_imgui{0.f, 0.f, 0.f, 1.f};
};

/** @brief ImGui test fixture for Yoga component tests. */
struct ImGuiFixture
{
    ImGuiFixture()
    {
        default_size_info.dpi               = 96;
        default_size_info.dpi_scale_factor  = 1.0f;
        default_size_info.viewport_size_x   = 1280;
        default_size_info.viewport_size_y   = 720;
        default_size_info.root_font_size    = 18;
        default_size_info.root_font_size_pt = 11;

        Slic3r::App::Yoga::Item::set_theme(&m_theme);
        root.callbacks().render_requested = [] {};

        IMGUI_CHECKVERSION();
        ctx = ImGui::CreateContext();
        ImGui::StyleColorsDark();

        ImGuiIO& io    = ImGui::GetIO();
        io.DisplaySize = ImVec2(1'280, 720);
        io.DeltaTime   = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.BackendRendererName = "UnitTest-NoRenderer";
        // NavEnableKeyboard is required for SetKeyboardFocusHere() / InputText focus to work.
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigMacOSXBehaviors = false;

        ImGui::NewFrame();
        process_textures();
        ImGui::PushID(Catch::getResultCapture().getCurrentTestName().c_str());
    }

    ~ImGuiFixture()
    {
        ImGui::PopID();
        ImGui::Render();
        ImGui::DestroyContext(ctx);
    }

    /** @brief Satisfy pending WantCreate texture requests with a dummy handle. */
    void process_textures()
    {
        for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
            if (tex->Status == ImTextureStatus_WantCreate) {
                tex->SetTexID((ImTextureID) 0x1);
                tex->SetStatus(ImTextureStatus_OK);
            }
        }
    }

    /** @brief Close the current frame and open a new one. IO events injected before this take effect in it. */
    void next_frame()
    {
        ImGui::PopID();
        ImGui::Render();
        ImGui::NewFrame();
        process_textures();
        ImGui::PushID(Catch::getResultCapture().getCurrentTestName().c_str());
    }

    /** @brief Advance one frame and render the RootItem. Call once as warm-up before injecting events. */
    void render()
    {
        next_frame();
        root.root_render(default_size_info);
    }

    void mouse_move(float x, float y)
    {
        ImGui::GetIO().AddMousePosEvent(x, y);
    }

    /** @brief Inject a vertical mouse wheel event and advance one frame. */
    void mouse_wheel(float y)
    {
        ImGui::GetIO().AddMouseWheelEvent(0.f, y);
        render();
    }

    void mouse_down(int btn = 0)
    {
        ImGui::GetIO().AddMouseButtonEvent(btn, true);
    }

    void mouse_up(int btn = 0)
    {
        ImGui::GetIO().AddMouseButtonEvent(btn, false);
    }

    /** @brief Simulate a full mouse click over 3 frames (hover → down → up). */
    void simulate_click(float x, float y, int btn = 0)
    {
        mouse_move(x, y);
        render();
        mouse_down(btn);
        render();
        mouse_up(btn);
        render();
    }

    /** @brief Advance two frames so a preceding request_focus() takes effect via ImGui's nav system. */
    void flush_focus()
    {
        render();
        render();
    }

    void key_down(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(key, true);
    }

    void key_up(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(key, false);
    }

    void key_tap(ImGuiKey key)
    {
        key_down(key);
        render();
        key_up(key);
        render();
    }

    /** @brief Inject UTF-8 characters and advance one frame. */
    void type_text(const char* str)
    {
        ImGui::GetIO().AddInputCharactersUTF8(str);
        render();
    }

    ImGuiContext* ctx;
    TestTheme m_theme;
    Slic3r::App::Yoga::SizeInfo default_size_info;
    Slic3r::App::Yoga::RootItem root;
};
