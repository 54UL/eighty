#pragma once

#include <Service/IAppService.hpp>
#include <atomic>

namespace eighty
{

    // Monolith mode: everything runs locally in-process.
    class LocalAppService : public IAppService
    {
    public:
        bool IsConnected() const override { return true; }
        std::string GetServerUrl() const override { return "local://embedded"; }
        bool IsMonitoring() const override { return monitoring_.load(); }

        void SetMonitoring(bool v) { monitoring_ = v; }

    private:
        std::atomic<bool> monitoring_{false};
    };

} // namespace eighty
