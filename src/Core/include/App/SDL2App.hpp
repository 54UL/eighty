#ifndef SDL_TINY_APP_H
#define SDL_TINY_APP_H

#include <App/App.hpp>
#include <App/EnginePipeline.hpp>
#include <App/PlatformWindow.hpp>

#include <memory>
#include <vector>
#include <functional>

#include <stdint.h>
#include <Dependency.hpp>
#include <Graphics/GLCompat.hpp>
#include <SDL.h>

struct ImGuiViewport;

namespace eighty
{
    class AppConfig;

    class SDL2App : public App
    {
    private:
        SDL_Window *window_;
        SDL_GLContext glContext_;

        bool runningStatus_;
        bool initialized_;
        SDL_Thread *eventThread_;
        SDL_mutex  *eventMutex_;

        float currentDeltaTime_;
        float currentAppTime_;

        glm::ivec2 mainWindowSize_;

        std::shared_ptr<EnginePipeline> currentEngine_;
        std::vector<std::shared_ptr<ExecutionPipeline>> executionPipelines_;

        const char * windowTitle_;
        WindowMode windowMode_ = WindowMode::Windowed;
        bool       vsync_      = false;
        int        fpsTarget_  = 244;
        float      opacity_    = 0.8f;
        bool       excludeFromCapture_ = true;
        bool       alwaysOnTop_        = true;
        bool       ignoreFocus_        = false;
        bool       hasFocus_           = true;
        bool       keyboardCapture_    = false;
        float      wallFrameMs_        = 0.f;   // smoothed wall-clock frame time
        float      hookScrollDelta_    = 0.f;
        float      clearColor_[4]      = {0.1f, 0.1f, 0.1f, 1.0f};

        // Platform-specific window features (tray, hooks, hotkeys, etc.)
        std::unique_ptr<PlatformWindow> platform_;

        // AppConfig-driven hotkey dispatch (set by UI after config is built)
        AppConfig* appConfig_ = nullptr;
        bool       enableTrayIcon_ = false;

    public:
         SDL2App(const char * windowTitle, bool enableTrayIcon = false);
        ~SDL2App();

    public:
        int Init(int argc, char **argv) override;
        int Exec() override;

        float GetDeltaTime() override;
        float GetAppTime();

        glm::ivec2 GetMainWindowSize() override;
        void AddExecutionPipeline(std::shared_ptr<ExecutionPipeline> engine) override;

        // Display settings
        void SetWindowMode(WindowMode mode) override;
        WindowMode GetWindowMode() const override;
        void SetVSync(bool enabled) override;
        bool GetVSync() const override;
        void SetResolution(int w, int h) override;
        void SetFPSTarget(int fps) override;
        int  GetFPSTarget() const override;
        float GetWallFrameMs() const override { return wallFrameMs_; }
        void  SetOpacity(float opacity) override;
        float GetOpacity() const override;
        void SetExcludeFromCapture(bool enabled) override;
        bool GetExcludeFromCapture() const override;
        void SetAlwaysOnTop(bool enabled) override;
        bool GetAlwaysOnTop() const override;
        void SetIgnoreFocus(bool enabled) override;
        bool GetIgnoreFocus() const override;
        bool HasFocus() const override;
        void SetKeyboardCapture(bool enabled) override;
        bool GetKeyboardCapture() const override;

        void SetAppConfig(AppConfig* config);
        void RegisterAllHotkeys();
        float ConsumeHookScrollDelta() override;
        void SetClearColor(float r, float g, float b, float a) { clearColor_[0]=r; clearColor_[1]=g; clearColor_[2]=b; clearColor_[3]=a; }
        PlatformWindow& GetPlatform() { return *platform_; }

        SDL_Window* GetMainWindow();
        SDL_GLContext* GetGLContext();
        void Dispose();

    private:
        void AppInput();
        void DrainHookEvents();
        void SetRunningStatus(bool running);
        bool IsRunning();

        // App execution pipeline, this is where the engine pipeline gets attach to
        void RenderingInit();
        void PrepareFrame();
        void PresentFrame();

        // Viewport hook: gives undocked panels OS window decorations
        static void ViewportCreateWindowHook(ImGuiViewport* vp);
        static void (*s_origCreateWindow_)(ImGuiViewport*);
    };
}

#endif
