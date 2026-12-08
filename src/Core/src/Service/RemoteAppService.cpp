#include <Service/RemoteAppService.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

using json = nlohmann::json;

namespace eighty
{

    RemoteAppService::RemoteAppService(HttpClient& http, ThreadRegistry& threads)
        : http_(http), threads_(threads)
    {}

    RemoteAppService::~RemoteAppService()
    {
        Disconnect();
    }

    void RemoteAppService::Connect(const std::string& address)
    {
        Disconnect();

        std::string url = address;
        if (url.find("://") == std::string::npos)
            url = "http://" + url;

        {
            std::lock_guard<std::mutex> lock(statusMutex_);
            serverUrl_ = url;
        }

        // Try to fetch status to verify connection
        FetchStatus();

        // Connect ENet feed (port = HTTP port + 1 by convention)
        // Parse host and port from URL, stripping any scheme prefix
        std::string host = address;
        auto schemePos = host.find("://");
        if (schemePos != std::string::npos)
            host = host.substr(schemePos + 3);

        uint16_t feedPort = 8100;
        auto colonPos = host.rfind(':');
        if (colonPos != std::string::npos)
        {
            try {
                int httpPort = std::stoi(host.substr(colonPos + 1));
                feedPort = static_cast<uint16_t>(std::min(httpPort + 1, 65535));
                host = host.substr(0, colonPos);
            } catch (const std::exception& e) {
                spdlog::warn("[RemoteAppService] Failed to parse port from '{}': {}", address, e.what());
            }
        }

        // Wire up chat sync: server broadcasts chat messages to us (with seq for recovery)
        feedClient_.SetChatSyncCallback(
            [this](uint32_t /*seq*/, const std::string& role, const std::string& content, int64_t timestamp)
            {
                ChatMessage msg;
                msg.role      = role;
                msg.content   = content;
                msg.timestamp = timestamp;
                std::lock_guard<std::mutex> lock(syncMutex_);
                syncQueue_.push(std::move(msg));
            });

        feedClient_.Connect(host, feedPort);

        spdlog::info("[RemoteAppService] Connected to {}", url);
    }

    void RemoteAppService::Disconnect()
    {
        feedClient_.SetChatSyncCallback(nullptr);  // prevent dangling this capture
        feedClient_.Disconnect();
        std::lock_guard<std::mutex> lock(statusMutex_);
        serverUrl_.clear();
        connected_ = false;
        lastTelemetry_ = {};
    }

    bool RemoteAppService::IsConnected() const
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        return connected_;
    }

    std::string RemoteAppService::GetServerUrl() const
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        return serverUrl_;
    }

    bool RemoteAppService::IsMonitoring() const
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        return lastTelemetry_.monitoring;
    }

    ServerTelemetry RemoteAppService::GetServerTelemetry() const
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        return lastTelemetry_;
    }

    float RemoteAppService::GetLatencyMs() const
    {
        return feedClient_.GetLatencyMs();
    }

    void RemoteAppService::FetchStatus()
    {
        std::string url;
        {
            std::lock_guard<std::mutex> lock(statusMutex_);
            url = serverUrl_;
        }
        if (url.empty()) return;

        try
        {
            auto response = http_.Get(url + "/api/status");
            if (response.Ok())
            {
                auto j = json::parse(response.body);
                std::lock_guard<std::mutex> lock(statusMutex_);
                connected_ = j.value("ok", false);
                lastTelemetry_.requestsServed = j.value("requests_served", (int64_t)0);
                lastTelemetry_.dataBroadcast  = j.value("ticks_broadcast", (int64_t)0);
                lastTelemetry_.clients        = j.value("clients", 0);
                lastTelemetry_.uptimeSec      = j.value("uptime_sec", 0);
                lastTelemetry_.monitoring     = j.value("monitoring", false);
                lastTelemetry_.hasHostClient  = j.value("has_host_client", false);
            }

            // Also fetch client list
            FetchClients();
        }
        catch (const std::exception& e)
        {
            spdlog::warn("[RemoteAppService] Status fetch failed: {}", e.what());
            std::lock_guard<std::mutex> lock(statusMutex_);
            connected_ = false;
        }
    }

    void RemoteAppService::FetchClients()
    {
        std::string url;
        {
            std::lock_guard<std::mutex> lock(statusMutex_);
            url = serverUrl_;
        }
        if (url.empty()) return;

        try
        {
            auto response = http_.Get(url + "/api/clients");
            if (response.Ok())
            {
                auto j = json::parse(response.body);
                if (j.value("ok", false) && j.contains("clients"))
                {
                    std::vector<ConnectedClientInfo> clients;
                    for (auto& c : j["clients"])
                    {
                        ConnectedClientInfo ci;
                        ci.address        = c.value("address", "");
                        ci.label          = c.value("label", "");
                        ci.role           = c.value("role", "ui");
                        ci.latencyMs      = c.value("rtt_ms", 0.f);
                        ci.connectedSince = c.value("connected", (int64_t)0);
                        clients.push_back(ci);
                    }
                    std::lock_guard<std::mutex> lock(clientsMutex_);
                    lastClients_ = std::move(clients);
                }
            }
        }
        catch (const std::exception& e)
        {
            spdlog::warn("[RemoteAppService] Clients fetch failed: {}", e.what());
        }
    }

    std::vector<ConnectedClientInfo> RemoteAppService::GetConnectedClients() const
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        return lastClients_;
    }

    std::vector<ChatMessage> RemoteAppService::DrainSyncedMessages()
    {
        std::lock_guard<std::mutex> lock(syncMutex_);
        std::vector<ChatMessage> result;
        while (!syncQueue_.empty())
        {
            result.push_back(std::move(syncQueue_.front()));
            syncQueue_.pop();
        }
        return result;
    }

    void RemoteAppService::Poll()
    {
        auto now = Clock::now();
        if (now - lastPollTime_ < std::chrono::seconds(5))
            return;
        if (pollInFlight_.load())
            return;
        lastPollTime_ = now;

        std::string url;
        {
            std::lock_guard<std::mutex> lock(statusMutex_);
            url = serverUrl_;
        }
        if (url.empty()) return;

        // Run status fetch off the UI thread
        pollInFlight_ = true;
        threads_.Submit([this]() {
            FetchStatus();  // also calls FetchClients()
            pollInFlight_ = false;
        });
    }

    std::string RemoteAppService::SendChat(const std::string& message,
                                            const std::string& systemPrompt)
    {
        std::string url;
        {
            std::lock_guard<std::mutex> lock(statusMutex_);
            url = serverUrl_;
        }
        if (url.empty()) return "";

        try
        {
            json body;
            body["message"] = message;
            if (!systemPrompt.empty())
                body["system"] = systemPrompt;

            auto response = http_.Post(url + "/api/chat", body.dump(),
                {{"Content-Type", "application/json"}});
            if (response.Ok())
            {
                auto j = json::parse(response.body);
                if (j.value("ok", false))
                    return j.value("content", "");
            }
        }
        catch (const std::exception& e)
        {
            spdlog::error("[RemoteAppService] Chat failed: {}", e.what());
        }
        return "";
    }

} // namespace eighty
