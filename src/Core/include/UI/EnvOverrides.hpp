#pragma once

#include <string>
#include <unordered_map>
#include <fstream>
#include <cstdlib>

namespace eighty
{
    struct EnvOverrides
    {
        struct Entry
        {
            std::string value;
            bool        overridden = false;
            bool        isSecret   = false;
        };
        std::unordered_map<std::string, Entry> entries;

        std::string Get(const std::string& key) const
        {
            auto it = entries.find(key);
            if (it != entries.end() && it->second.overridden)
                return it->second.value;
            const char* env = std::getenv(key.c_str());
            return env ? env : "";
        }

        bool IsSet(const std::string& key) const
        {
            auto it = entries.find(key);
            if (it != entries.end() && it->second.overridden)
                return !it->second.value.empty();
            return std::getenv(key.c_str()) != nullptr;
        }

        bool SaveToFile(const std::string& path) const
        {
            std::ofstream out(path);
            if (!out.is_open()) return false;
            out << "# Auto-generated env overrides\n";
            for (auto& [key, entry] : entries)
            {
                std::string val = Get(key);
                if (!val.empty())
                    out << key << "=" << val << "\n";
            }
            return out.good();
        }

        bool LoadFromFile(const std::string& path)
        {
            std::ifstream in(path);
            if (!in.is_open()) return false;
            std::string line;
            while (std::getline(in, line))
            {
                if (line.empty() || line[0] == '#') continue;
                auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                std::string key = line.substr(0, eq);
                std::string val = line.substr(eq + 1);
                auto it = entries.find(key);
                if (it != entries.end())
                {
                    it->second.value = val;
                    it->second.overridden = true;
                }
            }
            return true;
        }
    };

} // namespace eighty
