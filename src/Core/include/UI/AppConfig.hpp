#pragma once

#include <string>
#include <vector>
#include <functional>
#include <unordered_map>

namespace eighty
{
    struct ToggleEntry
    {
        std::string id;           // unique key e.g. "click_through"
        std::string displayName;  // shown in UI e.g. "Click-Through"
        std::string tooltip;      // hover help text
        bool        value = false;
        int         vkKey = 0;    // virtual-key code for hotkey (0 = no hotkey)
        std::string keyLabel;     // display label for the key e.g. "F6"

        std::function<void(bool)> onChange; // called when value flips
    };

    class AppConfig
    {
    public:
        AppConfig();

        // Register a new toggle — returns a reference to the entry for further setup
        ToggleEntry& Register(const std::string& id,
                              const std::string& displayName,
                              bool defaultValue,
                              int vkKey,
                              const std::string& tooltip = "");

        // Look up by id
        ToggleEntry*       Find(const std::string& id);
        const ToggleEntry* Find(const std::string& id) const;

        // Convenience get/set by id
        bool Get(const std::string& id) const;
        void Set(const std::string& id, bool value);
        void Toggle(const std::string& id);

        // Dispatch a hotkey press — finds the toggle bound to this VK and toggles it.
        // Returns true if handled.
        bool DispatchHotkey(int vkKey);

        // Rebind a toggle to a new key
        void Rebind(const std::string& id, int newVk);

        // Iterate all toggles (ordered by registration)
        const std::vector<ToggleEntry>& All() const { return entries_; }
        std::vector<ToggleEntry>&       All()       { return entries_; }

        // Register the standard set of toggles used by this app
        void RegisterDefaults();

        // VK code to display label
        static std::string VkToLabel(int vk);
        // Returns the last captured VK from WaitForKeyPress state (-1 if none)
        static int LabelToVk(const std::string& label);

    private:
        std::vector<ToggleEntry> entries_;
        std::unordered_map<std::string, size_t> index_; // id -> position in entries_
    };

} // namespace eighty
