#ifdef _WIN32
#include <Input/KeyboardHook.hpp>
#include <spdlog/spdlog.h>

namespace eighty
{

HHOOK KeyboardHook::s_hook_ = nullptr;
std::mutex KeyboardHook::s_mutex_;
std::vector<HookKeyEvent> KeyboardHook::s_events_;
bool KeyboardHook::s_toggleRequested_ = false;

void KeyboardHook::Install()
{
    if (s_hook_) return;
    s_toggleRequested_ = false;
    {
        std::lock_guard<std::mutex> lk(s_mutex_);
        s_events_.clear();
    }
    s_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelProc, nullptr, 0);
    if (s_hook_)
        spdlog::info("[KeyboardHook] Installed");
    else
        spdlog::error("[KeyboardHook] Failed to install (err={})", GetLastError());
}

void KeyboardHook::Remove()
{
    if (!s_hook_) return;
    UnhookWindowsHookEx(s_hook_);
    s_hook_ = nullptr;
    s_toggleRequested_ = false;
    {
        std::lock_guard<std::mutex> lk(s_mutex_);
        s_events_.clear();
    }
    spdlog::info("[KeyboardHook] Removed");
}

void KeyboardHook::Drain(std::vector<HookKeyEvent>& out)
{
    std::lock_guard<std::mutex> lk(s_mutex_);
    out = std::move(s_events_);
    s_events_.clear();
}

bool KeyboardHook::WasToggleRequested()
{
    bool v = s_toggleRequested_;
    s_toggleRequested_ = false;
    return v;
}

LRESULT CALLBACK KeyboardHook::LowLevelProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode != HC_ACTION)
        return CallNextHookEx(s_hook_, nCode, wParam, lParam);

    auto* kb = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
    DWORD vk = kb->vkCode;

    // Pass through injected events to avoid infinite loops
    if (kb->flags & LLKHF_INJECTED)
        return CallNextHookEx(s_hook_, nCode, wParam, lParam);

    // Always pass through Windows key
    if (vk == VK_LWIN || vk == VK_RWIN)
        return CallNextHookEx(s_hook_, nCode, wParam, lParam);

    bool altDown  = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;

    // Pass through Alt+Tab, Alt+F4, Alt+Escape (system shortcuts)
    if (altDown && (vk == VK_TAB || vk == VK_F4 || vk == VK_ESCAPE))
        return CallNextHookEx(s_hook_, nCode, wParam, lParam);

    // Pass through Ctrl+Alt+Delete
    if (ctrlDown && altDown && vk == VK_DELETE)
        return CallNextHookEx(s_hook_, nCode, wParam, lParam);

    bool pressed = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

    // F3 or bare Escape = toggle keyboard capture off
    if (pressed && (vk == VK_F3 || (vk == VK_ESCAPE && !ctrlDown && !altDown)))
    {
        s_toggleRequested_ = true;
        return 1; // swallow
    }

    // Build the event
    HookKeyEvent ev;
    ev.key = VKToImGuiKey(vk);
    ev.pressed = pressed;
    ev.ch = 0;

    // Convert to Unicode character (only for key-down, skip when Ctrl held)
    if (pressed && !ctrlDown)
    {
        BYTE keyState[256] = {};
        // Build key state from real-time async state for reliable ToUnicode
        keyState[VK_SHIFT]    = (GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 0x80 : 0;
        keyState[VK_LSHIFT]   = (GetAsyncKeyState(VK_LSHIFT) & 0x8000) ? 0x80 : 0;
        keyState[VK_RSHIFT]   = (GetAsyncKeyState(VK_RSHIFT) & 0x8000) ? 0x80 : 0;
        keyState[VK_CONTROL]  = 0; // cleared: we skipped ctrlDown above
        keyState[VK_MENU]     = (GetAsyncKeyState(VK_MENU) & 0x8000) ? 0x80 : 0;
        keyState[VK_LMENU]    = (GetAsyncKeyState(VK_LMENU) & 0x8000) ? 0x80 : 0;
        keyState[VK_RMENU]    = (GetAsyncKeyState(VK_RMENU) & 0x8000) ? 0x80 : 0;
        keyState[VK_CAPITAL]  = static_cast<BYTE>(GetKeyState(VK_CAPITAL) & 0x01);
        keyState[VK_NUMLOCK]  = static_cast<BYTE>(GetKeyState(VK_NUMLOCK) & 0x01);
        keyState[vk]          = 0x80; // the key itself is pressed

        wchar_t buf[4] = {};
        int result = ToUnicode(vk, kb->scanCode, keyState, buf, 4, 0);
        if (result > 0 && buf[0] >= 0x20) // printable character
            ev.ch = buf[0];
        else if (result < 0)
            ToUnicode(vk, kb->scanCode, keyState, buf, 4, 0); // clear dead key state
    }

    {
        std::lock_guard<std::mutex> lk(s_mutex_);
        s_events_.push_back(ev);
    }

    return 1; // swallow — don't pass to other apps
}

ImGuiKey KeyboardHook::VKToImGuiKey(DWORD vk)
{
    switch (vk)
    {
    case VK_TAB:        return ImGuiKey_Tab;
    case VK_LEFT:       return ImGuiKey_LeftArrow;
    case VK_RIGHT:      return ImGuiKey_RightArrow;
    case VK_UP:         return ImGuiKey_UpArrow;
    case VK_DOWN:       return ImGuiKey_DownArrow;
    case VK_PRIOR:      return ImGuiKey_PageUp;
    case VK_NEXT:       return ImGuiKey_PageDown;
    case VK_HOME:       return ImGuiKey_Home;
    case VK_END:        return ImGuiKey_End;
    case VK_INSERT:     return ImGuiKey_Insert;
    case VK_DELETE:     return ImGuiKey_Delete;
    case VK_BACK:       return ImGuiKey_Backspace;
    case VK_SPACE:      return ImGuiKey_Space;
    case VK_RETURN:     return ImGuiKey_Enter;
    case VK_ESCAPE:     return ImGuiKey_Escape;
    case VK_OEM_7:      return ImGuiKey_Apostrophe;
    case VK_OEM_COMMA:  return ImGuiKey_Comma;
    case VK_OEM_MINUS:  return ImGuiKey_Minus;
    case VK_OEM_PERIOD: return ImGuiKey_Period;
    case VK_OEM_2:      return ImGuiKey_Slash;
    case VK_OEM_1:      return ImGuiKey_Semicolon;
    case VK_OEM_PLUS:   return ImGuiKey_Equal;
    case VK_OEM_4:      return ImGuiKey_LeftBracket;
    case VK_OEM_5:      return ImGuiKey_Backslash;
    case VK_OEM_6:      return ImGuiKey_RightBracket;
    case VK_OEM_3:      return ImGuiKey_GraveAccent;
    case VK_CAPITAL:    return ImGuiKey_CapsLock;
    case VK_SCROLL:     return ImGuiKey_ScrollLock;
    case VK_NUMLOCK:    return ImGuiKey_NumLock;
    case VK_SNAPSHOT:   return ImGuiKey_PrintScreen;
    case VK_PAUSE:      return ImGuiKey_Pause;
    case VK_NUMPAD0:    return ImGuiKey_Keypad0;
    case VK_NUMPAD1:    return ImGuiKey_Keypad1;
    case VK_NUMPAD2:    return ImGuiKey_Keypad2;
    case VK_NUMPAD3:    return ImGuiKey_Keypad3;
    case VK_NUMPAD4:    return ImGuiKey_Keypad4;
    case VK_NUMPAD5:    return ImGuiKey_Keypad5;
    case VK_NUMPAD6:    return ImGuiKey_Keypad6;
    case VK_NUMPAD7:    return ImGuiKey_Keypad7;
    case VK_NUMPAD8:    return ImGuiKey_Keypad8;
    case VK_NUMPAD9:    return ImGuiKey_Keypad9;
    case VK_DECIMAL:    return ImGuiKey_KeypadDecimal;
    case VK_DIVIDE:     return ImGuiKey_KeypadDivide;
    case VK_MULTIPLY:   return ImGuiKey_KeypadMultiply;
    case VK_SUBTRACT:   return ImGuiKey_KeypadSubtract;
    case VK_ADD:        return ImGuiKey_KeypadAdd;
    case VK_LSHIFT:     return ImGuiKey_LeftShift;
    case VK_LCONTROL:   return ImGuiKey_LeftCtrl;
    case VK_LMENU:      return ImGuiKey_LeftAlt;
    case VK_LWIN:       return ImGuiKey_LeftSuper;
    case VK_RSHIFT:     return ImGuiKey_RightShift;
    case VK_RCONTROL:   return ImGuiKey_RightCtrl;
    case VK_RMENU:      return ImGuiKey_RightAlt;
    case VK_RWIN:       return ImGuiKey_RightSuper;
    case VK_APPS:       return ImGuiKey_Menu;
    case VK_F1:         return ImGuiKey_F1;
    case VK_F2:         return ImGuiKey_F2;
    case VK_F3:         return ImGuiKey_F3;
    case VK_F4:         return ImGuiKey_F4;
    case VK_F5:         return ImGuiKey_F5;
    case VK_F6:         return ImGuiKey_F6;
    case VK_F7:         return ImGuiKey_F7;
    case VK_F8:         return ImGuiKey_F8;
    case VK_F9:         return ImGuiKey_F9;
    case VK_F10:        return ImGuiKey_F10;
    case VK_F11:        return ImGuiKey_F11;
    case VK_F12:        return ImGuiKey_F12;
    default:
        if (vk >= '0' && vk <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (vk - '0'));
        if (vk >= 'A' && vk <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (vk - 'A'));
        return ImGuiKey_None;
    }
}

} // namespace eighty
#endif
