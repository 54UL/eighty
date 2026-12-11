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
        DrawContent();
        ImGui::End();
    }

    void ChatPanel::DrawOverlay()
    {
        DrainResponses();

        if (!pendingInput_.empty() && !waiting_)
        {
            inputBuf_ = pendingInput_;
            pendingInput_.clear();
            SendMessage();
        }

        // Fill the entire viewport — margins are handled at the SDL window level
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowViewport(vp->ID);
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::SetNextWindowSize(vp->Size);

        ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoScrollbar;

        ui::PushOverlayTheme();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::Begin("Chat", nullptr, flags);
        DrawOverlayContent();
        ImGui::End();
        ImGui::PopStyleVar(3);
        ui::PopOverlayTheme();
    }

    // ---- Shared message history area ----
    void ChatPanel::DrawHistory(float inputBarHeight)
    {
        ImGui::BeginChild("ChatHistory", ImVec2(0, -inputBarHeight), true);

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

        // Apply global scroll delta (from keyboard+scroll focus hook)
        if (pendingScrollDelta_ != 0.f)
        {
            float lineH = ImGui::GetTextLineHeightWithSpacing();
            float newY = ImGui::GetScrollY() - pendingScrollDelta_ * lineH * 3.f;
            ImGui::SetScrollY(newY);
            pendingScrollDelta_ = 0.f;
        }

        if (scrollToBottom_)
        {
            ImGui::SetScrollHereY(1.0f);
            scrollToBottom_ = false;
        }

        ImGui::EndChild();
    }

    // ---- Unified input bar (compact=true for overlay, false for normal) ----
    void ChatPanel::DrawInputBar(bool compact)
    {
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        bool noApi = !ctx_.chat || !ctx_.chat->IsAvailable();

        // AI toggle label: "AI" when on, "CH" (chat-only, no AI) when off
        const char* aiLabel = aiEnabled_ ? "AI" : "CH";
        float aiBtnW = ImGui::CalcTextSize(aiLabel).x + ImGui::GetStyle().FramePadding.x * 2.f;

        // Right-side buttons
        float sendBtnW = ImGui::CalcTextSize(">").x + ImGui::GetStyle().FramePadding.x * 2.f;
        float clearBtnW = compact ? 0.f : (ImGui::CalcTextSize("Clear").x + ImGui::GetStyle().FramePadding.x * 2.f + spacing);
        float warnW = noApi ? (ImGui::CalcTextSize("no key").x + spacing) : 0.f;

        float inputWidth = ImGui::GetContentRegionAvail().x
            - sendBtnW - aiBtnW - clearBtnW - warnW - spacing * 2.f;
        if (inputWidth < 80.f) inputWidth = 80.f;

        // Auto-focus in overlay, manual in normal
        if (compact || keyboardFocus)
            ImGui::SetKeyboardFocusHere();

        ImGui::PushItemWidth(inputWidth);
        bool enterPressed = ImGui::InputText("##chatinput", &inputBuf_,
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopItemWidth();

        bool canSend = !waiting_ && !inputBuf_.empty();
        if (enterPressed && canSend)
        {
            SendMessage();
            ImGui::SetKeyboardFocusHere(-1);
        }

        // Send button
        ImGui::SameLine();
        if (!canSend) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.35f);
        if (ImGui::Button(">") && canSend)
        {
            SendMessage();
            ImGui::SetKeyboardFocusHere(-1);
        }
        if (!canSend) ImGui::PopStyleVar();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Send (Enter)");

        // AI / CH toggle — colored button with text label
        ImGui::SameLine();
        ImVec4 aiOn(0.15f, 0.55f, 0.30f, 1.f);
        ImVec4 aiOff(0.45f, 0.35f, 0.15f, 1.f);
        ImVec4 btnCol = aiEnabled_ ? aiOn : aiOff;
        ImVec4 btnHov(std::min(btnCol.x + 0.12f, 1.f),
                      std::min(btnCol.y + 0.12f, 1.f),
                      std::min(btnCol.z + 0.12f, 1.f), 1.f);
        ImGui::PushStyleColor(ImGuiCol_Button, btnCol);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, btnHov);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, btnCol);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        if (ImGui::Button(aiLabel))
            aiEnabled_ = !aiEnabled_;
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s\nAI: sends to Claude\nCH: chat-only (no AI)", aiEnabled_ ? "Mode: AI" : "Mode: Chat");

        // Clear button (normal mode only)
        if (!compact)
        {
            ImGui::SameLine();
            if (ImGui::Button("Clear"))
            {
                history_.ClearActive();
                waiting_ = false;
            }
        }

        // No-API warning
        if (noApi)
        {
            ImGui::SameLine();
            ImGui::TextColored(ui::kColorWarning, "no key");
        }

        // Waiting indicator
        if (waiting_)
        {
            ImGui::SameLine();
            float t = (float)ImGui::GetTime();
            const char* dots[] = {".", "..", "..."};
            ImGui::TextColored(ui::kOverlayTextDim, "%s", dots[((int)(t * 2.f)) % 3]);
        }
    }

    void ChatPanel::DrawContent()
    {
        float inputBarHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        DrawHistory(inputBarHeight);
        DrawInputBar(false);
    }

    void ChatPanel::DrawOverlayContent()
    {
        float inputBarHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        DrawHistory(inputBarHeight);
        DrawInputBar(true);
    }

    bool ChatPanel::SendScreenshot(std::vector<uint8_t> screenshot)
    {
        if (waiting_ || screenshot.empty() || !ctx_.chat ||
            ctx_.chat->GetBackend() != ClaudeChat::Backend::CodexCli ||
            (ctx_.processingMode && *ctx_.processingMode != ProcessingMode::Local))
            return false;

        SendMessage(std::move(screenshot));
        return true;
    }

    void ChatPanel::SendMessage(std::vector<uint8_t> screenshot)
    {
        const bool hasScreenshot = !screenshot.empty();
        if (!hasScreenshot && inputBuf_.empty()) return;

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
            userMsg.content   = hasScreenshot
                ? "[Screenshot] Read the visible exercise and give me a concise hint for the next step."
                : inputBuf_;
            userMsg.timestamp = std::time(nullptr);
            history_.AddMessage(userMsg);

            // Broadcast user message to connected viewers
            if (ctx_.remoteService && ctx_.remoteService->IsConnected())
                ctx_.remoteService->GetFeedClient().SendChatSync(
                    userMsg.role, userMsg.content, userMsg.timestamp);

            std::string message = userMsg.content;
            if (!hasScreenshot)
                inputBuf_.clear();
            scrollToBottom_ = true;

            if ((hasScreenshot || aiEnabled_) && ctx_.chat && ctx_.chat->IsAvailable())
            {
                waiting_ = true;
                waitStartTime_ = ImGui::GetTime();
                ctx_.chat->SendMessageAsync(message, history_.ActiveMessages(), threads_, std::move(screenshot));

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
