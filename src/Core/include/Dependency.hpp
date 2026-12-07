#ifndef DEPENDECY_HPP
#define DEPENDECY_HPP

#include <memory>
#include <string>
#include <typeinfo>
#include <unordered_map>
#include <spdlog/spdlog.h>

namespace eighty
{
    class Dependency
    {
    public:
        static Dependency& getInstance()
        {
            static Dependency instance;
            return instance;
        }

        template <typename T>
        static void Register(std::shared_ptr<T> instance)
        {
            auto& self = getInstance();
            const std::string key = typeid(T).name();
            self.instances_[key] = std::static_pointer_cast<void>(instance);
            spdlog::info("DEPENDENCY REGISTERED [{}]", key);
        }

        template <typename T>
        static std::shared_ptr<T> Get()
        {
            auto& self = getInstance();
            const std::string key = typeid(T).name();
            auto it = self.instances_.find(key);
            if (it != self.instances_.end())
                return std::static_pointer_cast<T>(it->second);
            return nullptr;
        }

        static void Clear() { getInstance().instances_.clear(); }

    private:
        Dependency() = default;
        Dependency(const Dependency&) = delete;
        Dependency& operator=(const Dependency&) = delete;

        std::unordered_map<std::string, std::shared_ptr<void>> instances_;
    };
} // namespace eighty

#endif