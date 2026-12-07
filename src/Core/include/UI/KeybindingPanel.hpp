#pragma once

#include <UI/AppConfig.hpp>
#include <imgui.h>
#include <string>

namespace eighty
{
    class KeybindingPanel
    {
    public:
        explicit KeybindingPanel(AppConfig& config) : config_(config) {}
        void Draw(bool* open);

    private:
        AppConfig& config_;

        // Which toggle is currently waiting for a key press (-1 = none)
        int  rebindingIndex_ = -1;
        bool justStartedRebind_ = false;
    };

} // namespace eighty
