#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IWXMVM::Components::SessionDiagnostics
{
    enum class Part { Timeline, Scene };
    enum class Attempt { Unchanged, Saved, Failed, Waiting };
    enum class Asset { Dds, Prop, Clip, NativeProp };
    enum class FindingStatus { Missing, Unchecked };
    struct Finding
    {
        Asset kind;
        std::string name;  // Safe display name, never an absolute path.
        FindingStatus status = FindingStatus::Missing;
        bool operator==(const Finding&) const = default;
    };
    struct Findings
    {
        std::vector<Finding> list;
        bool incomplete = false;
        std::size_t inspected = 0;
        static constexpr std::size_t Limit = 48, Budget = 512;
        bool Next()
        {
            if (inspected < Budget)
            {
                ++inspected;
                return true;
            }
            incomplete = true;
            return false;
        }
        void Add(Asset kind, std::string_view reference, FindingStatus status = FindingStatus::Missing);
    };
    struct Snapshot
    {
        std::array<std::optional<std::chrono::system_clock::time_point>, 2> lastSaved;
        std::optional<Findings> findings;
    };

    inline std::string Leaf(std::string_view name)
    {
        name = name.substr(name.find_last_of("/\\") + 1);
        if (name.size() > 1 && name[1] == ':' &&
            ((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= 'A' && name[0] <= 'Z')))
            name.remove_prefix(2);
        name = name.substr(0, name.find(':'));
        std::string label;
        label.reserve(name.size() < 160 ? name.size() : 160);
        for (const char c : name)
        {
            const auto u = static_cast<unsigned char>(c);
            label.push_back(u < 32 || u == 127 ? '?' : c);
            if (label.size() == 160)
                break;
        }
        // Don't cut through the UTF-8 bytes of the final displayed character.
        if (name.size() > label.size())
        {
            while (!label.empty() && (static_cast<unsigned char>(label.back()) & 0xc0) == 0x80)
                label.pop_back();
            if (!label.empty() && static_cast<unsigned char>(label.back()) >= 0xc0)
                label.pop_back();
            label += "...";
        }
        return label.empty() ? "(unnamed)" : label;
    }

    inline void Findings::Add(Asset kind, std::string_view reference, FindingStatus status)
    {
        auto label = Leaf(reference);
        for (const auto& item : list)
            if (item.kind == kind && item.name == label && item.status == status)
                return;
        if (list.size() >= Limit)
        {
            incomplete = true;
            if (status == FindingStatus::Missing)
                for (auto item = list.rbegin(); item != list.rend(); ++item)
                    if (item->status == FindingStatus::Unchecked)
                    {
                        *item = {kind, std::move(label), status};
                        return;
                    }
        }
        else
            list.push_back({kind, std::move(label), status});
    }

    struct ReplayIdentity
    {
        std::string game, map, replay, file;
        bool Identified() const { return !replay.empty() || !file.empty(); }
        bool operator==(const ReplayIdentity&) const = default;
    };

    // Only fill a missing file within the same generation and already identified game/map/replay.
    // A name without a confirmed map isn't strong enough to carry any receipt into another identity.
    inline bool Completes(const ReplayIdentity& before, const ReplayIdentity& after)
    {
        return !before.game.empty() && before.game == after.game &&
               !before.replay.empty() && before.replay == after.replay &&
               !before.map.empty() && before.map == after.map &&
               (before.file.empty() || before.file == after.file);
    }

    class Ledger
    {
      public:
        // A default ticket is the explicit reset sent on PreDemoLoad. Captured tickets
        // from before that event can't re-create old evidence, even for the same file.
        struct Ticket
        {
            ReplayIdentity identity;
            std::uint64_t generation = 0;
        };

        Ticket Capture(ReplayIdentity identity)
        {
            std::lock_guard lock(mutex);
            return {std::move(identity), generation};
        }

        void SetCurrent(const Ticket& key)
        {
            std::lock_guard lock(mutex);
            if (!key.generation)
            {
                ResetLocked({});
                return;
            }
            if (key.generation != generation || key.identity == current)
                return;
            if (!key.identity.Identified())
            {
                if (current.Identified()) ResetLocked({});
                return;
            }
            if (!current.Identified() || Completes(current, key.identity))
                current = key.identity;
            else if (!Completes(key.identity, current))
                ResetLocked(key.identity);
            // A momentary loss of known metadata isn't a new receipt or an identity upgrade.
        }

        void Record(const Ticket& key, Part part, std::chrono::system_clock::time_point when)
        {
            std::lock_guard lock(mutex);
            if (AcceptWriteLocked(key))
                state.lastSaved[static_cast<std::size_t>(part)] = when;
        }
        void Report(const Ticket& key, Findings preflight)
        {
            std::lock_guard lock(mutex);
            if (AcceptWriteLocked(key))
                state.findings = std::move(preflight);
        }
        Snapshot Read(const Ticket& key)
        {
            std::lock_guard lock(mutex);
            return key.generation == generation && key.identity.Identified() && key.identity == current
                       ? state : Snapshot{};
        }
      private:
        bool AcceptWriteLocked(const Ticket& key)
        {
            if (key.generation != generation || !key.identity.Identified())
                return false;
            if (!current.Identified() || Completes(current, key.identity))
                current = key.identity;
            // A save that started with less information should not update a resolved replay's receipt.
            return key.identity == current;
        }
        void ResetLocked(ReplayIdentity next)
        {
            ++generation;
            current = std::move(next);
            state = {};
        }
        std::mutex mutex;
        std::uint64_t generation = 1;
        ReplayIdentity current;
        Snapshot state;
    };

    inline Ledger ledger;

    // For display/diagnostics only: don't pass local paths to a copied report. On Windows a drive path
    // must be rooted; skip UNC and device references rather than probing a network or device.
    inline bool LocalProbeAllowed(std::string_view path)
    {
        return path.find('\0') == path.npos && !path.starts_with("//") && !path.starts_with("\\\\");
    }
}
