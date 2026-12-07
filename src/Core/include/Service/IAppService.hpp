#pragma once

#include <string>
#include <vector>
#include <functional>

namespace eighty
{
    // Info about a connected client (from ENet FeedServer)
    struct ConnectedClientInfo
    {
        std::string address;
        std::string label;
        std::string role;       // "host" or "ui"
        float       latencyMs = 0.f;
        int64_t     connectedSince = 0;
    };

    // Generic server telemetry (fetched from remote or populated locally)
    struct ServerTelemetry
    {
        int64_t requestsServed = 0;
        int64_t dataBroadcast  = 0;
        int     clients        = 0;
        int     uptimeSec      = 0;
        bool    monitoring     = false;
        bool    hasHostClient  = false;
    };

    // Abstract service interface: local (monolith) or remote (client→server).
    class IAppService
    {
    public:
        virtual ~IAppService() = default;

        virtual bool IsConnected() const = 0;
        virtual std::string GetServerUrl() const = 0;
        virtual bool IsMonitoring() const = 0;

        // Server telemetry (meaningful in remote mode)
        virtual ServerTelemetry GetServerTelemetry() const { return {}; }

        // Network latency to server (-1 if local or disconnected)
        virtual float GetLatencyMs() const { return -1.f; }

        // Send a chat message through the server and get a response
        // Returns empty string on failure
        virtual std::string SendChat(const std::string& message,
                                     const std::string& systemPrompt = "") { return ""; }

        // Get list of connected clients (from server perspective)
        virtual std::vector<ConnectedClientInfo> GetConnectedClients() const { return {}; }
    };

} // namespace eighty
