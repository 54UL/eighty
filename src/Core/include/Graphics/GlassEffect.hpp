#pragma once

#include <Graphics/GLCompat.hpp>
#include <imgui.h>
#include <glm/glm.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

struct SDL_Window;

namespace eighty
{
    // GlassEffect provides two layers of glass rendering:
    //
    // 1. System blur-behind (Windows DWM acrylic) — blurs the desktop
    //    content behind the window for real transparency.
    //
    // 2. An OpenGL shader overlay that renders subtle glass effects
    //    (noise/frost, edge highlights, gradient sheen) on ImGui backgrounds.
    //    Used via ImDrawList::AddCallback.

    class GlassEffect
    {
    public:
        GlassEffect();
        ~GlassEffect();

        GlassEffect(const GlassEffect&) = delete;
        GlassEffect& operator=(const GlassEffect&) = delete;

        // ---- System blur-behind ----
        // Call once after window creation. Enables DWM acrylic blur on Windows.
        // tintColor is AABBGGRR format (alpha in high byte).
        void EnableBlurBehind(SDL_Window* window, uint32_t tintColor = 0x01000000);
        void DisableBlurBehind(SDL_Window* window);

        // ---- Shader overlay ----
        // Call once during Init (after GL context is ready).
        void InitShader(int windowWidth, int windowHeight);
        void Dispose();

        // Update screen dimensions (call on resize).
        void UpdateSize(int windowWidth, int windowHeight);

        // Render a glass-effect rectangle. Call this where you would
        // normally draw a background rect. It renders with the glass shader.
        // Typically used inside ImDrawList::AddCallback.
        void RenderGlassRect(ImVec2 min, ImVec2 max, float time);

        // ImGui draw callback — set as AddCallback userdata.
        // Uses the stored pending rect to render.
        static void ImGuiGlassCallback(const ImDrawList* parentList, const ImDrawCmd* cmd);

        // Queue a glass rect to be rendered via the next callback.
        void QueueGlassRect(ImDrawList* drawList, ImVec2 min, ImVec2 max);

        bool IsInitialized() const { return initialized_; }

    private:
        void CompileShader();

        bool     initialized_ = false;
        GLuint   program_     = 0;
        GLuint   vao_         = 0;
        GLuint   vbo_         = 0;
        GLuint   noiseTexture_= 0;

        // Uniforms
        GLint    uRectMin_    = -1;
        GLint    uRectMax_    = -1;
        GLint    uScreenSize_ = -1;
        GLint    uTime_       = -1;
        GLint    uNoiseTex_   = -1;

        int      screenW_     = 1;
        int      screenH_     = 1;

        // Pending rect for callback
        ImVec2   pendingMin_  = {};
        ImVec2   pendingMax_  = {};

        // Noise texture generation
        void GenerateNoiseTexture(int size);

#ifdef _WIN32
        bool     blurEnabled_ = false;
#endif
    };

} // namespace eighty
