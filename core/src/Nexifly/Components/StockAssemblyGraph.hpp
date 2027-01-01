#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace IWXMVM::Components::StockAssemblyGraph
{
    struct StockKey
    {
        std::string_view world;
        std::uint32_t drawIndex;
    };
    struct Item
    {
        std::optional<StockKey> self;
        std::optional<std::uint32_t> parentIndex;
        bool canParent = false;
    };
    enum class End
    {
        Root,
        Missing,
        Ambiguous,
        Cycle,
        Unsupported
    };
    struct Chain
    {
        std::vector<std::size_t> items;
        End end = End::Root;
    };
    // Resolves only an explicitly recorded stock index in the same map, never names or proximity.
    class Index
    {
        const std::vector<Item>& items;
        std::map<std::pair<std::string_view, std::uint32_t>, std::optional<std::size_t>> owners;

       public:
        explicit Index(const std::vector<Item>& in) : items(in)
        {
            for (std::size_t i = 0; i < in.size(); ++i)
                if (in[i].self)
                {
                    const auto k = *in[i].self;
                    auto [entry, added] = owners.try_emplace(std::pair{k.world, k.drawIndex}, i);
                    if (!added)
                        entry->second.reset();
                }
        }
        Chain Walk(StockKey self, std::optional<std::uint32_t> parent) const
        {
            Chain out;
            if (self.world.empty()) { out.end = End::Missing; return out; }
            const auto child = owners.find({self.world, self.drawIndex});
            if (child == owners.end())
            {
                out.end = End::Missing;
                return out;
            }
            if (!child->second)
            {
                out.end = End::Ambiguous;
                return out;
            }
            std::vector<bool> seen(items.size());
            seen[*child->second] = true;
            while (parent)
            {
                const auto found = owners.find({self.world, *parent});
                if (found == owners.end())
                {
                    out.end = End::Missing;
                    return out;
                }
                if (!found->second)
                {
                    out.end = End::Ambiguous;
                    return out;
                }
                const auto i = *found->second;
                if (seen[i])
                {
                    out.end = End::Cycle;
                    return out;
                }
                if (!items[i].canParent)
                {
                    out.end = End::Unsupported;
                    return out;
                }
                out.items.push_back(i);
                seen[i] = true;
                parent = items[i].parentIndex;
            }
            return out;
        }
    };
    inline bool Valid(const std::vector<Item>& items)
    {
        const Index index(items);
        for (const auto& item : items)
            if (item.parentIndex && (!item.self || index.Walk(*item.self, item.parentIndex).end != End::Root))
                return false;
        return true;
    }
}  // namespace IWXMVM::Components::StockAssemblyGraph
