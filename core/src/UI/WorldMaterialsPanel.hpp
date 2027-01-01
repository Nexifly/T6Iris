#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace IWXMVM::UI
{
    // Reveal the existing Look inspector even if this surface was already selected.
    void RequestWorldMaterialsFocus();
}

namespace IWXMVM::UI::WorldMaterialsPanel
{
    // Search text and "only" filters describe a particular catalog view, not a global preference.
    // A publication/renderer refresh is not a change of view; a new target or replay is.
    template <typename Search>
    class PickerFilters
    {
        std::string map_, replay_, target_;
        std::uint64_t epoch_{};
        std::size_t channel_{};
        unsigned generation_{};

    public:
        Search search{};
        bool only{};

        void Bind(std::string_view map, std::string_view replay, std::uint64_t epoch,
                  std::string_view target = {}, std::size_t channel = 0)
        {
            if (map_ == map && replay_ == replay && epoch_ == epoch && target_ == target && channel_ == channel)
                return;
            map_ = map;
            replay_ = replay;
            epoch_ = epoch;
            target_ = target;
            channel_ = channel;
            search.Clear();
            only = false;
            ++generation_;
        }

        // Also give ImGui's retained active text buffer a new identity on a scope change.
        int InputId() const { return static_cast<int>(generation_); }
    };

    // The map compiler names some layered faces *14n_15n(wpc/base:wpc/blend).
    // Parse the complete name before offering any component; a substring or a clipped name is not an identity.
    struct CompositeLayers
    {
        std::array<std::string_view, 4> names{};
        size_t count{};
    };

    constexpr CompositeLayers NamedLayers(std::string_view name)
    {
        if (name.size() > 255 || !name.starts_with('*') || !name.ends_with(')')) return {};
        const auto bracket = name.find('(');
        if (bracket == name.npos || bracket <= 1) return {};
        auto ids = name.substr(1, bracket - 1);
        size_t expected = 0;
        for (;;)
        {
            const auto delim = ids.find('_');
            auto id = ids.substr(0, delim);
            if (id.ends_with('n')) id.remove_suffix(1);
            if (id.empty() || id.find_first_not_of("0123456789") != id.npos || ++expected > 4) return {};
            if (delim == ids.npos) break;
            ids.remove_prefix(delim + 1);
        }
        if (expected < 2) return {};
        CompositeLayers result;
        auto layers = name.substr(bracket + 1, name.size() - bracket - 2);
        for (size_t i = 0; i < expected; ++i)
        {
            const auto delim = layers.find(':');
            const auto component = layers.substr(0, delim);
            if (component.size() <= 4 || component.size() > 128 || !component.starts_with("wpc/") ||
                component.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_./-") != component.npos ||
                (delim == layers.npos) != (i + 1 == expected)) return {};
            bool seen = false;
            for (size_t j = 0; j < result.count; ++j) seen |= result.names[j] == component;
            if (!seen) result.names[result.count++] = component;
            if (delim != layers.npos) layers.remove_prefix(delim + 1);
        }
        return result;
    }

    // Rush LCD posters share a scan-line color image with other screens and expose a
    // second color image for their artwork. A diffuse SRV is not a named artwork slot.
    constexpr bool HasAmbiguousLcdColor(std::string_view map, std::string_view target)
    {
        return map == "mp_paintball" && (target == "wpc/pai_paintball_lcd_screen01" ||
            target == "wpc/pai_paintball_poster01_lcd" || target == "wpc/pai_paintball_poster02_lcd");
    }

    struct LcdColorIntent
    {
        std::string replay, target;
        std::uint64_t epoch{};
        bool editShared{};

        void Bind(std::string_view map, std::string_view film, std::uint64_t generation, std::string_view surface)
        {
            if (film.empty() || !HasAmbiguousLcdColor(map, surface))
            {
                if (!target.empty()) *this = {};
                return;
            }
            if (replay == film && epoch == generation && target == surface)
                return;
            replay = film;
            epoch = generation;
            target = surface;
            editShared = false;
        }
    };

    enum class ChannelState { Original, Pending, Bound, Shared, Unavailable };

    // A saved texture choice is not proof that the renderer resolved it or that a draw used it.
    constexpr ChannelState ResolveChannel(bool selected, bool currentPublication, bool hasProblem, bool hasBinding)
    {
        if (!currentPublication)
            return ChannelState::Pending;
        if (hasProblem)
            return ChannelState::Unavailable;
        if (selected)
            return hasBinding ? ChannelState::Bound : ChannelState::Unavailable;
        return hasBinding ? ChannelState::Shared : ChannelState::Original;
    }

    constexpr bool ConfirmRestoreAll(std::string_view pendingReplay, std::uint64_t pendingRevision,
                                     std::string_view activeReplay, std::uint64_t activeRevision)
    {
        return !pendingReplay.empty() && pendingReplay == activeReplay && pendingRevision == activeRevision;
    }

    constexpr bool SameEditTarget(std::string_view map, std::string_view material, std::uint64_t revision,
                                  std::string_view activeMap, std::string_view activeMaterial,
                                  std::uint64_t activeRevision)
    {
        return !map.empty() && !material.empty() && map == activeMap && material == activeMaterial &&
               revision == activeRevision;
    }

    inline std::string FriendlyStockLabel(std::string_view canonical, std::string_view curated)
    {
        if (canonical.starts_with("wpc/")) canonical.remove_prefix(4);
        if (curated != canonical) return std::string(curated);
        std::string name;
        for (const auto ch : canonical)
        {
            if (ch == '_' || ch == '-' || ch == '/')
            {
                if (!name.empty() && name.back() != ' ') name += ' ';
            }
            else if ((name.empty() || name.back() == ' ') && ch >= 'a' && ch <= 'z')
                name += static_cast<char>(ch - 'a' + 'A');
            else
                name += ch;
        }
        if (!name.empty() && name.back() == ' ') name.pop_back();
        return name.empty() ? std::string(canonical) : name;
    }

    inline std::string CachedImageLabel(std::string_view filename)
    {
        constexpr std::string_view mark = " -- wmi-";
        if (const auto pos = filename.rfind(mark); pos != filename.npos && pos != 0 &&
            filename.size() - pos == mark.size() + 32 + 4 && filename.ends_with(".dds"))
        {
            const auto hash = filename.substr(pos + mark.size(), 32);
            if (hash.find_first_not_of("0123456789abcdef") == hash.npos)
                return std::string(filename.substr(0, pos));
        }
        return std::string(filename);
    }

    // Drafts in one continuous gesture retain the first authored value and last frame's result.
    template <typename Step, typename SameTarget, typename Finish>
    void Accumulate(std::optional<Step>& pending, Step step, SameTarget sameTarget, Finish finish)
    {
        if (pending && sameTarget(*pending, step))
        {
            pending->after = std::move(step.after);
            return;
        }
        if (auto previous = std::exchange(pending, std::nullopt))
            finish(std::move(*previous));
        pending = std::move(step);
    }
}
