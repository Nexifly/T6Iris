#pragma once
#include "StockSurfaceTextures.hpp"
#include <chrono>
#include <map>
#include <optional>

namespace IWXMVM::Components::PropImages
{
    using StockSurfaceTextures::View;
    struct Choice
    {
        std::string name;
        View preview;
        const void* image = nullptr; // only dereferenced by the game thread
    };
    struct Slot
    {
        std::string key, label;
        Choice original;
        std::vector<Choice> choices;
    };
    struct Catalog
    {
        std::string model;
        std::vector<Slot> slots;
    };
    struct UnavailableEdit
    {
        std::string key, label, donor;
        bool sourceMissing = false;
    };

    // Mirrors the identity checks used when submitting an instance's saved image plan.
    // A present choice is not proof that the renderer has submitted it this frame.
    inline std::vector<UnavailableEdit> UnavailableEdits(
        const Catalog* catalog, std::string_view model, const std::map<std::string, std::string>& saved)
    {
        std::vector<UnavailableEdit> missing;
        if (!catalog || catalog->model != model)
            return missing;
        for (const auto& [key, donor] : saved)
        {
            const auto slot = std::ranges::find(catalog->slots, key, &Slot::key);
            if (slot == catalog->slots.end())
                missing.push_back({key, {}, donor, true});
            else if (std::ranges::find(slot->choices, donor, &Choice::name) == slot->choices.end())
                missing.push_back({key, slot->label, donor, false});
        }
        return missing;
    }

    using Clock = std::chrono::steady_clock;
    struct Cached
    {
        std::shared_ptr<const Catalog> catalog;
        Clock::time_point nextScan{};
        unsigned attempts = 0;
    };
    inline constexpr unsigned MAX_SCANS = 4;
    inline std::mutex gate;
    inline std::string requested;
    inline std::map<std::string, Cached, std::less<>> catalogs;
    inline std::uint64_t generation = 0;

    inline bool CanScan(const Cached& cached, Clock::time_point now)
    {
        return (!cached.catalog || cached.catalog->slots.empty()) && cached.attempts < MAX_SCANS &&
               now >= cached.nextScan;
    }

    inline std::shared_ptr<const Catalog> Read(const std::string& model, bool request = false)
    {
        std::lock_guard lock(gate);
        const auto it = catalogs.find(model);
        if (request && (it == catalogs.end() || CanScan(it->second, Clock::now())))
            requested = model;
        return it == catalogs.end() ? nullptr : it->second.catalog;
    }

    inline std::optional<std::uint64_t> BeginScan(const std::string& model)
    {
        std::lock_guard lock(gate);
        auto& cached = catalogs[model];
        const auto now = Clock::now();
        if (!CanScan(cached, now))
            return std::nullopt;
        ++cached.attempts;
        cached.nextScan = now + std::chrono::seconds(cached.attempts);
        if (cached.attempts == MAX_SCANS && !cached.catalog)
        {
            auto unavailable = std::make_shared<Catalog>();
            unavailable->model = model;
            cached.catalog = std::move(unavailable);
        }
        return generation;
    }

    inline void Publish(std::uint64_t startedIn, std::shared_ptr<const Catalog> result)
    {
        std::lock_guard lock(gate);
        if (generation == startedIn)
        {
            const auto found = catalogs.find(result->model);
            if (found != catalogs.end())
                found->second.catalog = std::move(result);
        }
    }

    inline void Clear()
    {
        std::lock_guard lock(gate);
        ++generation;
        requested.clear();
        catalogs.clear();
    }
    inline std::string_view Family(std::string_view name)
    {
        for (std::string_view skip : {"decal","overlay","_ao_","lightmap","sky","fx_","shadow","emissive","_mask"})
            if (name.find(skip) != name.npos) return {};
        for (std::string_view kind : {"glass","metal","wood","fabric","plastic","concrete","brick","asphalt",
                                      "rubber","turf","gravel","stone","tile","painted","grass","foliage"})
            if (name.find(kind) != name.npos) return kind;
        return {};
    }
}
