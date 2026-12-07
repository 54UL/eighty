#include <Graphics/GlassEffect.hpp>
#include <spdlog/spdlog.h>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <SDL_syswm.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#endif

// ---- Shader sources (embedded) ----

static const char* kGlassVert = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPos;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)GLSL";

static const char* kGlassFrag = R"GLSL(
#version 330 core
out vec4 FragColor;

uniform vec2  uRectMin;    // in pixels (screen space, top-left origin)
uniform vec2  uRectMax;
uniform vec2  uScreenSize;
uniform float uTime;
uniform sampler2D uNoiseTex;

void main() {
    // Convert fragment coord to screen-space (top-left origin)
    vec2 fragScreen = vec2(gl_FragCoord.x, uScreenSize.y - gl_FragCoord.y);

    // Check if fragment is inside the rect
    if (fragScreen.x < uRectMin.x || fragScreen.x > uRectMax.x ||
        fragScreen.y < uRectMin.y || fragScreen.y > uRectMax.y) {
        discard;
    }

    // Normalized position within the rect [0,1]
    vec2 rectSize = uRectMax - uRectMin;
    vec2 uv = (fragScreen - uRectMin) / max(rectSize, vec2(1.0));

    // ---- Frosted noise layer ----
    vec2 noiseUV = uv * 3.0 + vec2(uTime * 0.01, uTime * 0.007);
    float noise = texture(uNoiseTex, noiseUV).r;
    float frost = noise * 0.03; // very subtle

    // ---- Edge highlight (glass refraction simulation) ----
    // Brighter near top edge, fading down — like light hitting glass
    float topHighlight = smoothstep(0.0, 0.15, uv.y);
    topHighlight = 1.0 - topHighlight;
    topHighlight *= 0.08;

    // Subtle side edge highlights
    float leftEdge  = smoothstep(0.0, 0.03, uv.x) * (1.0 - smoothstep(0.0, 0.03, uv.x));
    float rightEdge = smoothstep(0.97, 1.0, uv.x) * (1.0 - smoothstep(0.97, 1.0, uv.x));
    float edgeGlow = (leftEdge + rightEdge) * 0.04;

    // ---- Gradient sheen (diagonal light sweep) ----
    float sheen = (uv.x + uv.y) * 0.5;
    sheen = smoothstep(0.3, 0.7, sheen);
    sheen *= 0.04;

    // ---- Combine ----
    float brightness = frost + topHighlight + edgeGlow + sheen;

    // Output: additive white tint with low alpha
    FragColor = vec4(1.0, 1.0, 1.0, brightness);
}
)GLSL";

namespace eighty
{

GlassEffect::GlassEffect() = default;

GlassEffect::~GlassEffect()
{
    Dispose();
}

// ---- System blur-behind (Windows DWM) ----

void GlassEffect::EnableBlurBehind(SDL_Window* window, uint32_t tintColor)
{
#ifdef _WIN32
    if (!window) return;

    SDL_SysWMinfo wmInfo;
    SDL_VERSION(&wmInfo.version);
    if (!SDL_GetWindowWMInfo(window, &wmInfo))
    {
        spdlog::warn("[GlassEffect] SDL_GetWindowWMInfo failed: {}", SDL_GetError());
        return;
    }
    HWND hwnd = wmInfo.info.win.window;

    // Try Windows 10+ acrylic blur via undocumented SetWindowCompositionAttribute
    struct ACCENT_POLICY {
        DWORD AccentState;
        DWORD AccentFlags;
        DWORD GradientColor;  // AABBGGRR
        DWORD AnimationId;
    };

    struct WINDOWCOMPOSITIONATTRIBDATA {
        DWORD  Attrib;
        PVOID  pvData;
        SIZE_T cbData;
    };

    const DWORD ACCENT_ENABLE_ACRYLICBLURBEHIND = 4;
    const DWORD WCA_ACCENT_POLICY = 19;

    // Load from user32.dll
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32)
    {
        spdlog::warn("[GlassEffect] Could not get user32.dll handle");
        return;
    }

    using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);
    auto SetWindowCompositionAttribute = reinterpret_cast<SetWindowCompositionAttributeFn>(
        GetProcAddress(user32, "SetWindowCompositionAttribute"));

    if (!SetWindowCompositionAttribute)
    {
        // Fallback: try DWM blur (older Windows)
        DWM_BLURBEHIND bb = {};
        bb.dwFlags = DWM_BB_ENABLE;
        bb.fEnable = TRUE;
        HRESULT hr = DwmEnableBlurBehindWindow(hwnd, &bb);
        if (SUCCEEDED(hr))
        {
            blurEnabled_ = true;
            spdlog::info("[GlassEffect] DWM blur-behind enabled (legacy)");
        }
        else
            spdlog::warn("[GlassEffect] DwmEnableBlurBehindWindow failed: 0x{:08X}", (unsigned)hr);
        return;
    }

    ACCENT_POLICY accent = {};
    accent.AccentState  = ACCENT_ENABLE_ACRYLICBLURBEHIND;
    accent.AccentFlags  = 2;  // ACCENT_FLAG_DRAW_ALL
    accent.GradientColor = tintColor;

    WINDOWCOMPOSITIONATTRIBDATA data = {};
    data.Attrib = WCA_ACCENT_POLICY;
    data.pvData = &accent;
    data.cbData = sizeof(accent);

    BOOL result = SetWindowCompositionAttribute(hwnd, &data);
    if (result)
    {
        blurEnabled_ = true;
        spdlog::info("[GlassEffect] Acrylic blur-behind enabled (tint=0x{:08X})", tintColor);
    }
    else
        spdlog::warn("[GlassEffect] SetWindowCompositionAttribute failed");

#else
    (void)window;
    (void)tintColor;
    spdlog::info("[GlassEffect] Blur-behind not supported on this platform");
#endif
}

void GlassEffect::DisableBlurBehind(SDL_Window* window)
{
#ifdef _WIN32
    if (!window || !blurEnabled_) return;

    SDL_SysWMinfo wmInfo;
    SDL_VERSION(&wmInfo.version);
    if (!SDL_GetWindowWMInfo(window, &wmInfo)) return;
    HWND hwnd = wmInfo.info.win.window;

    DWM_BLURBEHIND bb = {};
    bb.dwFlags = DWM_BB_ENABLE;
    bb.fEnable = FALSE;
    DwmEnableBlurBehindWindow(hwnd, &bb);
    blurEnabled_ = false;
#else
    (void)window;
#endif
}

// ---- Noise texture ----

void GlassEffect::GenerateNoiseTexture(int size)
{
    std::vector<unsigned char> pixels(size * size);
    // Simple pseudo-random noise
    unsigned int seed = 42;
    for (int i = 0; i < size * size; ++i)
    {
        seed = seed * 1103515245 + 12345;
        pixels[i] = static_cast<unsigned char>((seed >> 16) & 0xFF);
    }

    glGenTextures(1, &noiseTexture_);
    glBindTexture(GL_TEXTURE_2D, noiseTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, size, size, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// ---- Shader compilation ----

void GlassEffect::CompileShader()
{
    auto compile = [](GLenum type, const char* src) -> GLuint {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[512];
            glGetShaderInfoLog(s, 512, nullptr, log);
            spdlog::error("[GlassEffect] Shader compile error: {}", log);
            glDeleteShader(s);
            return 0;
        }
        return s;
    };

    GLuint vs = compile(GL_VERTEX_SHADER, kGlassVert);
    GLuint fs = compile(GL_FRAGMENT_SHADER, kGlassFrag);
    if (!vs || !fs) return;

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);

    GLint linked = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512];
        glGetProgramInfoLog(program_, 512, nullptr, log);
        spdlog::error("[GlassEffect] Shader link error: {}", log);
        glDeleteProgram(program_);
        program_ = 0;
    }

    glDeleteShader(vs);
    glDeleteShader(fs);

    if (program_)
    {
        uRectMin_    = glGetUniformLocation(program_, "uRectMin");
        uRectMax_    = glGetUniformLocation(program_, "uRectMax");
        uScreenSize_ = glGetUniformLocation(program_, "uScreenSize");
        uTime_       = glGetUniformLocation(program_, "uTime");
        uNoiseTex_   = glGetUniformLocation(program_, "uNoiseTex");
    }
}

// ---- Init / Dispose ----

void GlassEffect::InitShader(int windowWidth, int windowHeight)
{
    if (initialized_) return;

    screenW_ = windowWidth;
    screenH_ = windowHeight;

    CompileShader();
    if (!program_) return;

    GenerateNoiseTexture(128);

    // Fullscreen quad VAO/VBO
    float quad[] = {
        -1.f, -1.f,
         1.f, -1.f,
        -1.f,  1.f,
         1.f,  1.f,
    };

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glBindVertexArray(0);

    initialized_ = true;
    spdlog::info("[GlassEffect] Shader initialized ({}x{})", screenW_, screenH_);
}

void GlassEffect::Dispose()
{
    if (program_) { glDeleteProgram(program_); program_ = 0; }
    if (vao_)     { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (vbo_)     { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (noiseTexture_) { glDeleteTextures(1, &noiseTexture_); noiseTexture_ = 0; }
    initialized_ = false;
}

void GlassEffect::UpdateSize(int w, int h)
{
    screenW_ = w > 0 ? w : 1;
    screenH_ = h > 0 ? h : 1;
}

// ---- Rendering ----

void GlassEffect::RenderGlassRect(ImVec2 min, ImVec2 max, float time)
{
    if (!initialized_ || !program_) return;

    // Save GL state that ImGui cares about
    GLint lastProgram = 0, lastVao = 0, lastTex = 0;
    GLboolean lastBlend = GL_FALSE, lastDepth = GL_FALSE;
    GLint lastBlendSrc = 0, lastBlendDst = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &lastProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &lastVao);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lastTex);
    lastBlend = glIsEnabled(GL_BLEND);
    lastDepth = glIsEnabled(GL_DEPTH_TEST);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &lastBlendSrc);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &lastBlendDst);

    // Set up for glass rendering
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, noiseTexture_);
    glUniform1i(uNoiseTex_, 0);

    glUniform2f(uRectMin_, min.x, min.y);
    glUniform2f(uRectMax_, max.x, max.y);
    glUniform2f(uScreenSize_, (float)screenW_, (float)screenH_);
    glUniform1f(uTime_, time);

    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // Restore GL state
    glUseProgram(lastProgram);
    glBindVertexArray(lastVao);
    glBindTexture(GL_TEXTURE_2D, lastTex);
    if (lastBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (lastDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glBlendFunc(lastBlendSrc, lastBlendDst);
}

// ---- ImGui integration ----

// Static instance pointer for the callback (ImGui callbacks can't capture state)
static GlassEffect* s_activeGlass = nullptr;
static float        s_glassTime   = 0.f;

void GlassEffect::ImGuiGlassCallback(const ImDrawList* /*parentList*/, const ImDrawCmd* cmd)
{
    if (!s_activeGlass || !s_activeGlass->IsInitialized()) return;

    // The rect is encoded in the callback user data as two ImVec2s
    auto* rect = static_cast<ImVec4*>(cmd->UserCallbackData);
    if (!rect) return;

    ImVec2 rMin(rect->x, rect->y);
    ImVec2 rMax(rect->z, rect->w);
    s_activeGlass->RenderGlassRect(rMin, rMax, s_glassTime);
}

void GlassEffect::QueueGlassRect(ImDrawList* drawList, ImVec2 min, ImVec2 max)
{
    if (!initialized_ || !drawList) return;

    s_activeGlass = this;
    s_glassTime   = (float)ImGui::GetTime();

    // Allocate the rect data — ImGui owns the draw list memory until end of frame
    // We use a small static ring buffer for rect storage
    static ImVec4 rectStorage[32];
    static int    rectIndex = 0;
    int idx = rectIndex++ & 31;

    rectStorage[idx] = ImVec4(min.x, min.y, max.x, max.y);
    drawList->AddCallback(ImGuiGlassCallback, &rectStorage[idx]);
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

} // namespace eighty
