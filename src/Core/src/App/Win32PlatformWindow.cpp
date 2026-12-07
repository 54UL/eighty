#ifdef _WIN32

#include <App/Win32PlatformWindow.hpp>
#include <SDL.h>
#include <SDL_syswm.h>
#include <shellapi.h>
#include <spdlog/spdlog.h>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

#define WM_TRAYICON (WM_APP + 1)
#define IDM_EXIT    40001

namespace eighty
{

    static HWND GetHWNDFromSDL(SDL_Window* window)
    {
        if (!window) return nullptr;
        SDL_SysWMinfo wmInfo;
        SDL_VERSION(&wmInfo.version);
        if (SDL_GetWindowWMInfo(window, &wmInfo))
            return wmInfo.info.win.window;
        return nullptr;
    }

    void Win32PlatformWindow::Init(SDL_Window* window)
    {
        hwnd_ = GetHWNDFromSDL(window);
        initialized_ = (hwnd_ != nullptr);
        if (!initialized_)
            spdlog::warn("[Win32Platform] Failed to get HWND from SDL window");
    }

    void Win32PlatformWindow::Shutdown()
    {
        if (!initialized_) return;
        RemoveTrayIcon();
        keyboardHook_.Remove();
        initialized_ = false;
    }

    void Win32PlatformWindow::SetExcludeFromCapture(bool enabled)
    {
        if (!hwnd_) return;
        SetWindowDisplayAffinity(hwnd_, enabled ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
    }

    void Win32PlatformWindow::SetAlwaysOnTop(bool enabled)
    {
        alwaysOnTop_ = enabled;
        if (!hwnd_) return;
        SetWindowPos(hwnd_, enabled ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    void Win32PlatformWindow::ReassertTopMost()
    {
        if (!hwnd_ || !alwaysOnTop_) return;
        SetWindowPos(hwnd_, HWND_TOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    void Win32PlatformWindow::SetClickThrough(bool enabled)
    {
        if (!hwnd_) return;
        LONG exStyle = GetWindowLong(hwnd_, GWL_EXSTYLE);
        if (enabled)
            exStyle |= (WS_EX_TRANSPARENT | WS_EX_LAYERED);
        else
            exStyle &= ~WS_EX_TRANSPARENT;
        SetWindowLong(hwnd_, GWL_EXSTYLE, exStyle);
    }

    void Win32PlatformWindow::RegisterGlobalHotkey(int id, int vk)
    {
        RegisterHotKey(nullptr, id, 0, vk);
    }

    void Win32PlatformWindow::UnregisterGlobalHotkey(int id)
    {
        ::UnregisterHotKey(nullptr, id);
    }

    int Win32PlatformWindow::PollHotkey()
    {
        MSG msg;
        while (PeekMessage(&msg, nullptr, WM_HOTKEY, WM_HOTKEY, PM_REMOVE))
        {
            // Map hotkey IDs to VK codes
            if (msg.wParam == 1)      return VK_F6;
            else if (msg.wParam == 2) return VK_F3;
        }
        return 0;
    }

    void Win32PlatformWindow::InstallKeyboardHook()
    {
        keyboardHook_.Install();
    }

    void Win32PlatformWindow::RemoveKeyboardHook()
    {
        keyboardHook_.Remove();
    }

    bool Win32PlatformWindow::IsKeyboardHookInstalled() const
    {
        return keyboardHook_.IsInstalled();
    }

    bool Win32PlatformWindow::WasHookToggleRequested()
    {
        return keyboardHook_.WasToggleRequested();
    }

    void Win32PlatformWindow::DrainHookEvents(std::vector<PlatformKeyEvent>& out)
    {
        std::vector<HookKeyEvent> hookEvents;
        keyboardHook_.Drain(hookEvents);
        out.reserve(hookEvents.size());
        for (auto& ev : hookEvents)
            out.push_back({static_cast<int>(ev.key), ev.pressed, static_cast<uint16_t>(ev.ch)});
    }

    void Win32PlatformWindow::HideFromTaskbar()
    {
        if (!hwnd_) return;
        LONG exStyle = GetWindowLong(hwnd_, GWL_EXSTYLE);
        exStyle |= WS_EX_TOOLWINDOW;
        exStyle &= ~WS_EX_APPWINDOW;
        SetWindowLong(hwnd_, GWL_EXSTYLE, exStyle);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }

    void Win32PlatformWindow::CreateTrayIcon(const char* tooltip, std::function<void()> onExit)
    {
        if (!hwnd_) return;
        trayExitCallback_ = std::move(onExit);

        NOTIFYICONDATAW nid = {};
        nid.cbSize   = sizeof(nid);
        nid.hWnd     = hwnd_;
        nid.uID      = 1;
        nid.uFlags   = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = WM_TRAYICON;

        HICON appIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        nid.hIcon = appIcon ? appIcon : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));

        // Convert tooltip to wide string
        if (tooltip)
        {
            int len = MultiByteToWideChar(CP_UTF8, 0, tooltip, -1, nullptr, 0);
            if (len > 0 && len < 128)
                MultiByteToWideChar(CP_UTF8, 0, tooltip, -1, nid.szTip, 128);
        }

        if (Shell_NotifyIconW(NIM_ADD, &nid))
        {
            trayCreated_ = true;
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            origWndProc_ = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(TrayWndProc)));
            spdlog::info("[Win32Platform] System tray icon created");
        }
        else
            spdlog::warn("[Win32Platform] Failed to create tray icon");
    }

    void Win32PlatformWindow::RemoveTrayIcon()
    {
        if (!trayCreated_ || !hwnd_) return;

        NOTIFYICONDATAW nid = {};
        nid.cbSize = sizeof(nid);
        nid.hWnd   = hwnd_;
        nid.uID    = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        trayCreated_ = false;

        if (origWndProc_)
        {
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origWndProc_));
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            origWndProc_ = nullptr;
        }
    }

    uint32_t Win32PlatformWindow::GetClipboardSequence()
    {
        return GetClipboardSequenceNumber();
    }

    std::string Win32PlatformWindow::GetClipboardText()
    {
        std::string result;
        if (!OpenClipboard(nullptr)) return result;
        HANDLE hData = GetClipboardData(CF_UNICODETEXT);
        if (hData)
        {
            auto* wstr = static_cast<const wchar_t*>(GlobalLock(hData));
            if (wstr)
            {
                int len = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
                if (len > 1)
                {
                    result.resize(len - 1);
                    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, result.data(), len, nullptr, nullptr);
                }
                GlobalUnlock(hData);
            }
        }
        CloseClipboard();
        return result;
    }

    LRESULT CALLBACK Win32PlatformWindow::TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<Win32PlatformWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->origWndProc_)
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        if (msg == WM_TRAYICON)
        {
            UINT event = LOWORD(lParam);
            if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU)
            {
                POINT pt;
                GetCursorPos(&pt);

                HMENU hMenu = CreatePopupMenu();
                AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L"Exit");

                SetForegroundWindow(hwnd);
                int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY,
                    pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(hMenu);
                PostMessage(hwnd, WM_NULL, 0, 0);

                if (cmd == IDM_EXIT && self->trayExitCallback_)
                    self->trayExitCallback_();
            }
            return 0;
        }

        return CallWindowProcW(self->origWndProc_, hwnd, msg, wParam, lParam);
    }

} // namespace eighty

#endif // _WIN32
