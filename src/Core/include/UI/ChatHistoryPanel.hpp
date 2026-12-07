#pragma once

#include <UI/ChatHistory.hpp>
#include <UI/UIConstants.hpp>
#include <imgui.h>

namespace eighty
{

    class ChatHistoryPanel
    {
    public:
        explicit ChatHistoryPanel(ChatHistory& history);
        void Draw(bool* open);

        // True if the user switched conversation this frame
        bool ConversationChanged() const { return changed_; }

    private:
        ChatHistory& history_;
        bool changed_ = false;
    };

} // namespace eighty
