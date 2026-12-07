#pragma once
#ifdef _WIN32

#include <App/PlatformWindow.hpp>
#include <Input/KeyboardHook.hpp>

#include <windows.h>
#include <functional>

struct SDL_Window;

namespace eighty
{

    class Win32PlatformWindow : public PlatformWindow
    {
    public:
        Win32PlatformWindow() = default;
        ~Win32PlatformWindow() override { Shutdown(); }

        void Init(SDL_Window* window) override;
        void Shutdown() override;

        void SetExcludeFromCapture(bool enabled) override;
        void SetAlwaysOnTop(bool enabled) override;
        void ReassertTopMost() override;
        void SetClickThrough(bool enabled) override;

        void RegisterGlobalHotkey(int id, int vk) override;
        void UnregisterGlobalHotkey(int id) override;
        int  PollHotkey() override;

        void InstallKeyboardHook() override;
        void RemoveKeyboardHook() override;
        bool IsKeyboardHookInstalled() const override;
        bool WasHookToggleRequested() override;
        void DrainHookEvents(std::vector<PlatformKeyEvent>& out) override;

        void CreateTrayIcon(const char* tooltip, std::function<void()> onExit) override;
        void RemoveTrayIcon() override;
        void HideFromTaskbar() override;

        uint32_t GetClipboardSequence() override;
        std::string GetClipboardText() override;

        HWND GetHWND() const { return hwnd_; }

    private:
        static LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

        HWND    hwnd_         = nullptr;
        WNDPROC origWndProc_  = nullptr;
        bool    trayCreated_  = false;
        bool    alwaysOnTop_  = false;
        bool    initialized_  = false;

        KeyboardHook keyboardHook_;
        std::function<void()> trayExitCallback_;
    };

} // namespace eighty

#endif // _WIN32
