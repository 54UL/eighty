#pragma once

#include <string>

namespace eighty
{
    struct ServerEvent
    {
        std::string type;       // e.g. "timer", "data", "chat"
        std::string topic;      // e.g. channel/topic name
        std::string payload;    // JSON or raw payload
        int64_t     timestamp = 0;
    };

    class IServerAction
    {
    public:
        virtual ~IServerAction() = default;

        virtual std::string Name() const = 0;
        virtual bool Validate() { return true; }
        virtual bool Execute(const ServerEvent& event) = 0;
    };

} // namespace eighty
