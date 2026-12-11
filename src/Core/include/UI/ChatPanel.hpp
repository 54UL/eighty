#pragma once

#include <UI/UIContext.hpp>
#include <UI/SyntaxHighlight.hpp>
#include <UI/ChatHistory.hpp>
#include <AI/IChatProvider.hpp>
#include <AI/ClaudeChat.hpp>
#include <Threading/ThreadRegistry.hpp>
#include <imgui.h>

#include <atomic>
#include <string>
#include <vector>

namespace eighty
{
    class ChatPanel
    {
    public:
        explicit ChatPanel(UIContext& ctx, ThreadRegistry& threads, ChatHistory& history);
        void Draw(bool* open);
        void DrawOverlay();  // borderless, no title bar — for ChatOnly view mode
        void SetPendingInput(const std::string& text);
        void AppendToInput(const std::string& text);
        bool SendScreenshot(std::vector<uint8_t> screenshot);

        bool keyboardFocus = false;  // keep keyboard focus on chat input
        void ScrollToBottom() { scrollToBottom_ = true; }
        void AddScrollDelta(float delta) { pendingScrollDelta_ += delta; }

    private:
        void DrawContent();       // full content (history + input bar)
        void DrawOverlayContent();// history + compact input bar
        void DrawHistory(float inputBarHeight);
        void DrawInputBar(bool compact);
        void SendMessage(std::vector<uint8_t> screenshot = {});
        void DrainResponses();

        UIContext&       ctx_;
        ThreadRegistry& threads_;
        ChatHistory&    history_;

        std::string     inputBuf_;
        std::string     pendingInput_;
        bool scrollToBottom_ = false;
        std::atomic<bool> waiting_{false};
        double waitStartTime_ = 0.0;
        int   copiedIndex_   = -1;
        float copiedTimer_   = 0.f;
        bool  aiEnabled_     = true;
        float pendingScrollDelta_ = 0.f;
    };

} // namespace eighty
