#pragma once

#include <AI/IChatProvider.hpp>
#include <Http/HttpClient.hpp>
#include <Threading/ThreadRegistry.hpp>
#include <mutex>

namespace eighty
{
    class ClaudeChat : public IChatProvider
    {
    public:
        struct Config
        {
            std::string apiKey;
            std::string model      = "claude-sonnet-4-20250514";
            std::string promptsDir = "config/prompts/";
            int         maxTokens  = 2048;
            bool        useCLI     = true;
            int         maxHistoryMessages = 20;
            int         cliTimeoutSeconds  = 90;
        };

        ClaudeChat(HttpClient& http, const Config& config);

        std::string Name() const override { return "Claude AI"; }
        bool IsAvailable() const override { return config_.useCLI || !config_.apiKey.empty(); }
        void SetApiKey(const std::string& key) { config_.apiKey = key; }
        void SetUseCLI(bool enabled) { config_.useCLI = enabled; }
        bool GetUseCLI() const { return config_.useCLI; }

        ChatResponse SendMessage(
            const std::string& message,
            const std::vector<ChatMessage>& history = {}) override;

        ChatResponse SendMessageWithSystem(
            const std::string& systemPrompt,
            const std::string& message,
            const std::vector<ChatMessage>& history = {}) override;

        void SendMessageAsync(
            const std::string& message,
            const std::vector<ChatMessage>& history,
            ThreadRegistry& threads);

        template <typename Fn>
        size_t DrainResults(Fn&& fn)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            size_t count = pending_.size();
            for (auto& r : pending_)
                fn(std::move(r));
            pending_.clear();
            return count;
        }

    private:
        ChatResponse CallApi(const std::string& systemPrompt,
                             const std::string& message,
                             const std::vector<ChatMessage>& history);
        ChatResponse CallCLI(const std::string& systemPrompt,
                             const std::string& message,
                             const std::vector<ChatMessage>& history);
        ChatResponse ParseResponse(const std::string& responseBody);
        std::vector<ChatMessage> TrimHistory(const std::vector<ChatMessage>& history) const;

        HttpClient& http_;
        Config      config_;
        std::string systemPrompt_;

        std::mutex                  mutex_;
        std::vector<ChatResponse>   pending_;
    };

} // namespace eighty
