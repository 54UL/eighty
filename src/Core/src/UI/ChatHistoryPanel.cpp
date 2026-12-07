#include <UI/ChatHistoryPanel.hpp>
#include <ctime>
#include <cstdio>

namespace eighty
{

    ChatHistoryPanel::ChatHistoryPanel(ChatHistory& history)
        : history_(history)
    {}

    void ChatHistoryPanel::Draw(bool* open)
    {
        changed_ = false;

        ImGui::Begin("Chat History", open);

        // New Chat button
        if (ImGui::Button("New Chat"))
        {
            history_.NewConversation();
            changed_ = true;
        }

        ImGui::Separator();

        // List all conversations, most recent first
        auto& all = history_.All();
        int activeId = history_.ActiveId();

        for (int i = (int)all.size() - 1; i >= 0; --i)
        {
            auto& conv = all[i];
            ImGui::PushID(conv.id);

            bool isActive = (conv.id == activeId);
            if (isActive)
                ImGui::PushStyleColor(ImGuiCol_Text, ui::kColorAccent);

            // Conversation entry: title + message count
            char label[128];
            snprintf(label, sizeof(label), "%s (%zu msgs)###conv",
                     conv.title.c_str(), conv.messages.size());

            if (ImGui::Selectable(label, isActive))
            {
                history_.SetActive(conv.id);
                changed_ = true;
            }

            if (isActive)
                ImGui::PopStyleColor();

            // Right-click context menu for delete
            if (ImGui::BeginPopupContextItem())
            {
                if (ImGui::MenuItem("Delete"))
                {
                    history_.Delete(conv.id);
                    changed_ = true;
                    ImGui::EndPopup();
                    ImGui::PopID();
                    break; // iterator invalidated
                }
                ImGui::EndPopup();
            }

            // Show timestamp on hover
            if (ImGui::IsItemHovered() && conv.updatedAt > 0)
            {
                char timeBuf[64];
                std::time_t t = static_cast<std::time_t>(conv.updatedAt);
                std::strftime(timeBuf, sizeof(timeBuf), "%Y-%m-%d %H:%M", std::localtime(&t));
                ImGui::SetTooltip("Last updated: %s", timeBuf);
            }

            ImGui::PopID();
        }

        ImGui::End();
    }

} // namespace eighty
