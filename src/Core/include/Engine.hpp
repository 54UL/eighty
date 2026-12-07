#pragma once

#include <Paths.hpp>
#include <App/EnginePipeline.hpp>
#include <Dependencies/Globals.hpp>
#include <Threading/ThreadRegistry.hpp>

#ifndef EIGHTY_HEADLESS
#include <App/App.hpp>
#include <Graphics/Rendering.hpp>
#include <Graphics/Rendering/Entities/Camera.hpp>
#include <Input/PlayerInput.hpp>
#include <imgui.h>
#endif

#include <memory>
#include <vector>
#include <array>
#include <spdlog/spdlog.h>

namespace eighty
{
    struct ChannelSample
    {
        float durationMs = 0.f;
        bool  async      = false;
    };

    struct ThreadDebugInfo
    {
        static constexpr int kHistorySize = 96;

        ChannelSample mainThread;
        ChannelSample rendering;
        float updatePhaseMs  = 0.f;
        float presentPhaseMs = 0.f;

        std::array<float, kHistorySize> mainThreadHistory {};
        std::array<float, kHistorySize> renderingHistory  {};
        std::array<float, kHistorySize> frameHistory      {};
        int historyOffset = 0;

        void PushSample()
        {
            mainThreadHistory[historyOffset] = mainThread.durationMs;
            renderingHistory[historyOffset] = rendering.durationMs;
            frameHistory    [historyOffset] = updatePhaseMs + presentPhaseMs;
            historyOffset = (historyOffset + 1) % kHistorySize;
        }
    };

    class Engine final : public EnginePipeline
    {
    public:
#ifndef EIGHTY_HEADLESS
        std::shared_ptr<App>            appInstance_;
        std::shared_ptr<Camera>         camera_;
        Rendering                       renderEngine_;
        PlayerInput                     inputSystem_;
#endif
        std::shared_ptr<Globals>        globals_;
        ThreadDebugInfo                 threadDebugInfo_;
        ThreadRegistry                  threadRegistry_;

    public:
#ifndef EIGHTY_HEADLESS
        explicit Engine(std::shared_ptr<App> appInstance);
#else
        Engine();
#endif
        ~Engine() override;

        void LoadGlobals(const std::string &fileName);
        void StoreGlobals(const std::string &fileName) const;
        void ConfigResource();

        // Engine pipeline
        void Init() override;
        void Update() override;
        void PrepareFrame() override;
        void PresentFrame() override;
#ifndef EIGHTY_HEADLESS
        PlayerInput* GetInputSystem() override;
#endif
    };
} // namespace eighty
