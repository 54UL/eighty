#include <UI/ChatPanel.hpp>
#include <Stopwatch.hpp>
#include <imgui_stdlib.h>
#include <spdlog/spdlog.h>
#include <ctime>

namespace eighty
{

    ChatPanel::ChatPanel(UIContext& ctx, ThreadRegistry& threads, ChatHistory& history)
        : ctx_(ctx), threads_(threads), history_(history)
    {}

    void ChatPanel::Draw(bool* open)
    {
        DrainResponses();

        // Consume pending input from clipboard watcher
        if (!pendingInput_.empty() && !waiting_)
        {
            inputBuf_ = pendingInput_;
            pendingInput_.clear();
            SendMessage();
        }

        ImGui::Begin("Chat", open);

        // Chat history area — fill everything except the input bar at the bottom
        float inputBarHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        ImGui::BeginChild("ChatHistory", ImVec2(0, -inputBarHeight), true);

        // Decay "Copied!" feedback timer
        if (copiedTimer_ > 0.f)
            copiedTimer_ -= ImGui::GetIO().DeltaTime;

        auto& messages = history_.ActiveMessages();
        for (int idx = 0; idx < (int)messages.size(); ++idx)
        {
            auto& msg = messages[idx];

            // Right-aligned Copy button per message
            {
                float btnWidth = ImGui::CalcTextSize("Copy").x + ImGui::GetStyle().FramePadding.x * 2.f;
                float regionW  = ImGui::GetContentRegionAvail().x;
                ImGui::PushID(idx);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + regionW - btnWidth);
                if (copiedIndex_ == idx && copiedTimer_ > 0.f)
                    ImGui::TextColored(ui::kColorAccent, "Copied!");
                else if (ImGui::SmallButton("Copy"))
                {
                    ImGui::SetClipboardText(msg.content.c_str());
                    copiedIndex_ = idx;
                    copiedTimer_ = 1.5f;
                }
                ImGui::PopID();
            }

            if (msg.role == "user")
            {
                if (msg.remote)
                    ImGui::TextColored(ui::kColorNeutral, "Remote:");
                else
                    ImGui::TextColored(ui::kColorAccent, "You:");

                // Selectable read-only text for user messages
                ImGui::PushID(idx + 10000);
                ImVec2 textSize = ImGui::CalcTextSize(msg.content.c_str(), nullptr, false,
                    ImGui::GetContentRegionAvail().x);
                float height = textSize.y + ImGui::GetStyle().FramePadding.y * 2.f;
                ImGui::InputTextMultiline("##usermsg", &msg.content,
                    ImVec2(-FLT_MIN, height),
                    ImGuiInputTextFlags_ReadOnly);
                ImGui::PopID();
            }
            else if (msg.role == "assistant")
            {
                ImGui::TextColored(ui::kColorHighlight, msg.remote ? "Claude (remote):" : "Claude:");
                if (msg.latencyMs > 0.0)
                {
                    ImGui::SameLine();
                    ImGui::TextColored(ui::kColorNeutral, "(%s)",
                        Stopwatch::FormatElapsed(msg.latencyMs).c_str());
                }
                ui::RenderHighlightedText(msg.content, ImGui::GetStyleColorVec4(ImGuiCol_Text));
            }
            else
            {
                ImGui::TextColored(ui::kColorDisabled, "[%s]", msg.role.c_str());
                ImGui::SameLine();
                ImGui::TextWrapped("%s", msg.content.c_str());
            }
            ImGui::Separator();
        }

        if (waiting_)
        {
            float time = (float)ImGui::GetTime();
            double elapsed = ImGui::GetTime() - waitStartTime_;
            const char* spinner = "|/-\\";
            ImGui::TextColored(ui::kColorHighlight, "Claude is thinking %c (%.0fs)",
                spinner[(int)(time * 4.f) % 4], elapsed);
        }

        if (scrollToBottom_)
        {
            ImGui::SetScrollHereY(1.0f);
            scrollToBottom_ = false;
        }

        ImGui::EndChild();

        // ---- Input bar: [input field fills width] [AI] [New] [Clear] ----
        float aiBtnWidth    = ImGui::CalcTextSize("AI").x + ImGui::GetStyle().FramePadding.x * 2.f;
        float newBtnWidth   = ImGui::CalcTextSize("New").x + ImGui::GetStyle().FramePadding.x * 2.f;
        float clearBtnWidth = ImGui::CalcTextSize("Clear").x + ImGui::GetStyle().FramePadding.x * 2.f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;

        // No-API-key warning width (so we can reserve space if needed)
        bool noApi = !ctx_.chat || !ctx_.chat->IsAvailable();
        float warnWidth = 0.f;
        if (noApi)
            warnWidth = ImGui::CalcTextSize("(no API key)").x + spacing;

        // Input field: fill remaining width after buttons (and optional warning)
        float inputWidth = ImGui::GetContentRegionAvail().x
            - aiBtnWidth - newBtnWidth - clearBtnWidth - spacing * 3.f - warnWidth;
        if (inputWidth < 100.f) inputWidth = 100.f;

        if (keyboardFocus)
            ImGui::SetKeyboardFocusHere();

        ImGui::PushItemWidth(inputWidth);
        bool enterPressed = ImGui::InputText("##chatinput", &inputBuf_,
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopItemWidth();

        // Send on Enter
        bool canSend = !waiting_ && !inputBuf_.empty();
        if (enterPressed && canSend)
        {
            SendMessage();
            // Re-focus the input after sending so you can keep typing
            ImGui::SetKeyboardFocusHere(-1);
        }

        // AI toggle button
        ImGui::SameLine();
        bool aiWasOff = !aiEnabled_;
        if (aiWasOff)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        if (ImGui::Button("AI"))
            aiEnabled_ = !aiEnabled_;
        if (aiWasOff)
            ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("AI processing: %s", aiEnabled_ ? "ON" : "OFF");

        // New Chat button
        ImGui::SameLine();
        if (ImGui::Button("New"))
        {
            history_.NewConversation();
            waiting_ = false;
            scrollToBottom_ = true;
        }

        // Clear button
        ImGui::SameLine();
        if (ImGui::Button("Clear"))
        {
            history_.ClearActive();
            waiting_ = false;
        }

        if (noApi)
        {
            ImGui::SameLine();
            ImGui::TextColored(ui::kColorWarning, "(no API key)");
        }

        ImGui::End();
    }

    void ChatPanel::SendMessage()
    {
        if (inputBuf_.empty()) return;

        bool useRemote = ctx_.processingMode
                      && *ctx_.processingMode == ProcessingMode::Remote
                      && ctx_.remoteService
                      && ctx_.remoteService->IsConnected();

        if (useRemote)
        {
            if (!aiEnabled_)
            {
                // Remote mode, AI off: send as plain chat via sync, no AI processing
                ChatMessage userMsg;
                userMsg.role      = "user";
                userMsg.content   = inputBuf_;
                userMsg.timestamp = std::time(nullptr);
                history_.AddMessage(userMsg);

                ctx_.remoteService->GetFeedClient().SendChatSync(
                    userMsg.role, userMsg.content, userMsg.timestamp);

                inputBuf_.clear();
                scrollToBottom_ = true;
            }
            else
            {
                // Remote mode, AI on: send via server for AI processing.
                // Don't add messages locally — the server will broadcast
                // them back via ChatSync to all clients.
                std::string message = std::move(inputBuf_);
                inputBuf_.clear();
                scrollToBottom_ = true;
                waiting_ = true;
                waitStartTime_ = ImGui::GetTime();

                threads_.Submit([this, message]() {
                    std::string response = ctx_.remoteService->SendChat(message);
                    if (response.empty())
                        waiting_ = false;
                });
            }

            if (ctx_.telemetry)
                ctx_.telemetry->chatMessages++;
        }
        else
        {
            // Local mode: process locally
            ChatMessage userMsg;
            userMsg.role      = "user";
            userMsg.content   = inputBuf_;
            userMsg.timestamp = std::time(nullptr);
            history_.AddMessage(userMsg);

            // Broadcast user message to connected viewers
            if (ctx_.remoteService && ctx_.remoteService->IsConnected())
                ctx_.remoteService->GetFeedClient().SendChatSync(
                    userMsg.role, userMsg.content, userMsg.timestamp);

            std::string message = std::move(inputBuf_);
            inputBuf_.clear();
            scrollToBottom_ = true;

            if (aiEnabled_ && ctx_.chat && ctx_.chat->IsAvailable())
            {
                waiting_ = true;
                waitStartTime_ = ImGui::GetTime();
                ctx_.chat->SendMessageAsync(message, history_.ActiveMessages(), threads_);

                if (ctx_.telemetry)
                    ctx_.telemetry->chatMessages++;
            }
            else if (aiEnabled_)
            {
                ChatMessage errMsg;
                errMsg.role      = "assistant";
                errMsg.content   = "No chat backend available. Set a Claude API key or connect to a remote server.";
                errMsg.timestamp = std::time(nullptr);
                history_.AddMessage(errMsg);
                scrollToBottom_ = true;
            }
        }
    }

    void ChatPanel::SetPendingInput(const std::string& text)
    {
        if (!text.empty())
            pendingInput_ = text;
    }

    void ChatPanel::AppendToInput(const std::string& text)
    {
        if (text.empty()) return;
        if (!inputBuf_.empty() && inputBuf_.back() != ' ')
            inputBuf_ += ' ';
        inputBuf_ += text;
    }

    void ChatPanel::DrainResponses()
    {
        // Drain synced messages from remote server (broadcast via ENet)
        if (ctx_.remoteService)
        {
            bool isHost = ctx_.processingMode
                       && *ctx_.processingMode == ProcessingMode::Local;

            auto synced = ctx_.remoteService->DrainSyncedMessages();
            for (auto& msg : synced)
            {
                bool isAssistant = (msg.role == "assistant");

                // Host already adds its own messages locally before broadcasting.
                // Skip echoed messages to avoid duplicates.
                if (isHost)
                {
                    auto& msgs = history_.ActiveMessages();
                    bool dup = false;
                    // Check recent messages (last 5) for a match
                    for (int i = (int)msgs.size() - 1; i >= 0 && i >= (int)msgs.size() - 5; --i)
                    {
                        if (msgs[i].role == msg.role && msgs[i].content == msg.content)
                        {
                            dup = true;
                            break;
                        }
                    }
                    if (dup) continue;
                }

                msg.remote = true;
                history_.AddMessage(std::move(msg));
                scrollToBottom_ = true;
                if (isAssistant)
                    waiting_ = false;
            }
        }

        // Drain local async responses
        if (!ctx_.chat || !waiting_) return;

        ctx_.chat->DrainResults([this](ChatResponse&& resp) {
            ChatMessage assistantMsg;
            assistantMsg.role      = "assistant";
            assistantMsg.timestamp = resp.timestamp;
            assistantMsg.latencyMs = resp.latencyMs;

            if (resp.ok)
                assistantMsg.content = resp.content;
            else
                assistantMsg.content = "[Error] " + resp.error;

            // Broadcast assistant response to connected viewers
            if (ctx_.remoteService && ctx_.remoteService->IsConnected())
                ctx_.remoteService->GetFeedClient().SendChatSync(
                    assistantMsg.role, assistantMsg.content, assistantMsg.timestamp);

            history_.AddMessage(std::move(assistantMsg));
            scrollToBottom_ = true;
            waiting_ = false;
        });
    }

} // namespace eighty
