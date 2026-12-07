#include <UI/KeybindingPanel.hpp>
#include <spdlog/spdlog.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace eighty
{

void KeybindingPanel::Draw(bool* open)
{
    ImGui::Begin("Keybindings", open, ImGuiWindowFlags_AlwaysAutoResize);

    ImGui::TextDisabled("Click a keybinding to change it. Press Escape to unbind.");
    ImGui::Separator();
    ImGui::Spacing();

    auto& entries = config_.All();

    if (ImGui::BeginTable("##keybindings", 4,
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Toggle",  ImGuiTableColumnFlags_WidthStretch, 0.35f);
        ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 50.f);
        ImGui::TableSetupColumn("Hotkey",  ImGuiTableColumnFlags_WidthStretch, 0.30f);
        ImGui::TableSetupColumn("Action",  ImGuiTableColumnFlags_WidthFixed, 60.f);
        ImGui::TableHeadersRow();

        for (int i = 0; i < (int)entries.size(); ++i)
        {
            auto& entry = entries[i];
            ImGui::PushID(i);
            ImGui::TableNextRow();

            // Name + tooltip
            ImGui::TableNextColumn();
            ImGui::Text("%s", entry.displayName.c_str());
            if (!entry.tooltip.empty() && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", entry.tooltip.c_str());

            // Enabled checkbox
            ImGui::TableNextColumn();
            if (ImGui::Checkbox("##en", &entry.value))
            {
                if (entry.onChange) entry.onChange(entry.value);
            }

            // Hotkey button
            ImGui::TableNextColumn();
            bool isRebinding = (rebindingIndex_ == i);
            if (isRebinding)
            {
                ImGui::Button("[ Press a key... ]", ImVec2(-1, 0));

#ifdef _WIN32
                // Scan for any key press
                for (int vk = 1; vk < 256; ++vk)
                {
                    // Skip modifier-only keys while scanning
                    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
                        vk == VK_LSHIFT || vk == VK_RSHIFT ||
                        vk == VK_LCONTROL || vk == VK_RCONTROL ||
                        vk == VK_LMENU || vk == VK_RMENU ||
                        vk == VK_LWIN || vk == VK_RWIN)
                        continue;

                    if (GetAsyncKeyState(vk) & 1)
                    {
                        if (justStartedRebind_)
                        {
                            justStartedRebind_ = false;
                            continue;
                        }

                        if (vk == VK_ESCAPE)
                        {
                            // Escape = unbind
                            config_.Rebind(entry.id, 0);
                        }
                        else
                        {
                            config_.Rebind(entry.id, vk);
                        }
                        rebindingIndex_ = -1;
                        break;
                    }
                }
#else
                // Non-Windows: just cancel on click elsewhere
                if (ImGui::IsMouseClicked(0) && !ImGui::IsItemHovered())
                    rebindingIndex_ = -1;
#endif
            }
            else
            {
                const char* label = entry.vkKey != 0 ? entry.keyLabel.c_str() : "None";
                if (ImGui::Button(label, ImVec2(-1, 0)))
                {
                    rebindingIndex_ = i;
                    justStartedRebind_ = true;
                }
            }

            // Reset button
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("Reset"))
            {
                // Toggles get their default key back from RegisterDefaults
                // For now just clear
                config_.Rebind(entry.id, 0);
            }

            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Hotkeys work globally, even when the window is unfocused.");

    ImGui::End();
}

} // namespace eighty
