#pragma once

#include <Service/IAppService.hpp>
#include <AI/IChatProvider.hpp>
#include <Net/UdpFeed.hpp>
#include <Http/HttpClient.hpp>
#include <Threading/ThreadRegistry.hpp>

#include <atomic>
#include <chrono>
#include <mutex>
#include <queue>
#include <string>
#include <memory>

namespace eighty
{

    // Client mode: connects to remote AppServer via HTTP + ENet feed.
    class RemoteAppService : public IAppService
    {
    public:
        RemoteAppService(HttpClient& http, ThreadRegistry& threads);
        ~RemoteAppService();

        // Connect to a remote server (e.g. "localhost:8099")
        void Connect(const std::string& address);
        void Disconnect();

        bool IsConnected() const override;
        std::string GetServerUrl() const override;
        bool IsMonitoring() const override;
        ServerTelemetry GetServerTelemetry() const override;
        float GetLatencyMs() const override;

        std::string SendChat(const std::string& message,
                             const std::string& systemPrompt = "") override;

        std::vector<ConnectedClientInfo> GetConnectedClients() const override;

        // Call periodically (e.g. from UI tick) to refresh status + client list
        void Poll();

        // Drain queued chat sync messages (call from UI thread)
        // Returns messages received from server broadcast since last drain.
        std::vector<ChatMessage> DrainSyncedMessages();

        // Access the ENet feed client for real-time data
        FeedClient& GetFeedClient() { return feedClient_; }

    private:
        void FetchStatus();
        void FetchClients();

        HttpClient&     http_;
        ThreadRegistry& threads_;
        FeedClient      feedClient_;

        mutable std::mutex statusMutex_;
        std::string        serverUrl_;
        ServerTelemetry    lastTelemetry_;
        bool               connected_ = false;

        mutable std::mutex clientsMutex_;
        std::vector<ConnectedClientInfo> lastClients_;

        using Clock = std::chrono::steady_clock;
        Clock::time_point lastPollTime_;
        std::atomic<bool> pollInFlight_{false};

        mutable std::mutex syncMutex_;
        std::queue<ChatMessage> syncQueue_;
    };

} // namespace eighty
