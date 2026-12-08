#include <Server/AppServer.hpp>
#include <spdlog/spdlog.h>
#include <thread>
#include <ctime>

namespace eighty
{
    AppServer::AppServer() : AppServer(Config{}) {}

    AppServer::AppServer(const Config& config)
        : config_(config)
        , threads_(2)
    {
        http_ = std::make_unique<HttpClient>(threads_);
        spdlog::info("[AppServer] Initialized (poll interval: {}s)", config_.pollIntervalSec);
    }

    AppServer::~AppServer()
    {
        Stop();
    }

    void AppServer::AddAction(std::unique_ptr<IServerAction> action)
    {
        spdlog::info("[AppServer] Registered action: {}", action->Name());
        if (!action->Validate())
            spdlog::warn("[AppServer] Action '{}' validation failed", action->Name());
        actions_.push_back(std::move(action));
    }

    void AppServer::Run()
    {
        running_ = true;
        spdlog::info("[AppServer] Starting main loop...");

        while (running_)
        {
            PollCycle();

            auto deadline = std::chrono::steady_clock::now()
                          + std::chrono::seconds(config_.pollIntervalSec);

            while (running_ && std::chrono::steady_clock::now() < deadline)
            {
                // The idle callback (FeedServer::Poll) blocks up to 1ms inside
                // enet_host_service, so no additional sleep is needed here.
                // This keeps relay latency under 1ms while avoiding busy-spin.
                if (idleCallback_)
                    idleCallback_();
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }

        spdlog::info("[AppServer] Stopped");
    }

    void AppServer::Stop()
    {
        running_ = false;
    }

    void AppServer::PollCycle()
    {
        ServerEvent event;
        event.type      = "timer";
        event.topic     = "poll";
        event.timestamp = std::time(nullptr);

        FireActions(event);
    }

    void AppServer::FireActions(const ServerEvent& event) const {
        for (auto& action : actions_)
        {
            try
            {
                bool ok = action->Execute(event);
                if (!ok)
                    spdlog::error("[AppServer] Action '{}' failed", action->Name());
            }
            catch (const std::exception& e)
            {
                spdlog::error("[AppServer] Action '{}' threw: {}", action->Name(), e.what());
            }
        }
    }

} // namespace eighty
