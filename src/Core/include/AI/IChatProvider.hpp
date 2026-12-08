#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace eighty
{
    struct ChatMessage
    {
        std::string role;       // "user", "assistant", "system"
        std::string content;
        int64_t     timestamp = 0;
        double      latencyMs = 0.0;   // how long this response took (assistant only)
        bool        remote    = false;  // true if received from remote peer via sync
    };

    struct ChatResponse
    {
        std::string content;
        bool        ok = true;
        std::string error;
        int64_t     timestamp = 0;
        double      latencyMs = 0.0;   // round-trip time for this response
    };

    class IChatProvider
    {
    public:
        virtual ~IChatProvider() = default;

        virtual std::string Name() const = 0;
        virtual bool IsAvailable() const = 0;

        virtual ChatResponse SendMessage(
            const std::string& message,
            const std::vector<ChatMessage>& history = {}) = 0;

        virtual ChatResponse SendMessageWithSystem(
            const std::string& systemPrompt,
            const std::string& message,
            const std::vector<ChatMessage>& history = {})
        {
            return SendMessage(message, history);
        }
    };

} // namespace eighty
