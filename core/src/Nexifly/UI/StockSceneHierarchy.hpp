#pragma once

#include "Nexifly/Components/StockAssemblyGraph.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace IWXMVM::UI::StockSceneHierarchy
{
    using Components::StockAssemblyGraph::Item;
    using Components::StockAssemblyGraph::StockKey;

    struct Row
    {
        std::size_t item;
        std::optional<std::size_t> parent;
        std::size_t children = 0;
        bool missingOrUnsupportedParent = false;
        std::size_t depth = 0;
    };

    enum class EndOfChain
    {
        Root,
        Missing,
        Ambiguous,
        Cycle
    };

    struct Ancestors
    {
        std::vector<std::size_t> items;
        EndOfChain end = EndOfChain::Root;
    };

    // Inspect authored ancestry, including incomplete chains, without inferring missing links.
    // A repeated or ambiguous index is never turned into an action that selects the wrong object.
    inline Ancestors FindAncestors(const std::vector<Item>& items, std::size_t child)
    {
        Ancestors out;
        if (child >= items.size() || !items[child].self)
            return out;
        if (!items[child].parentIndex)
            return out;
        const auto key = *items[child].self;
        const auto world = key.world;
        if (world.empty())
        {
            out.end = EndOfChain::Missing;
            return out;
        }
        // A duplicate child key is just as ambiguous as a duplicate parent:
        // the two records can point to different parents for the same stock mesh.
        for (std::size_t i = 0; i < items.size(); ++i)
            if (i != child && items[i].self && items[i].self->world == world &&
                items[i].self->drawIndex == key.drawIndex)
            {
                out.end = EndOfChain::Ambiguous;
                return out;
            }
        std::vector<bool> seen(items.size());
        seen[child] = true;
        while (const auto parent = items[child].parentIndex)
        {
            std::optional<std::size_t> found;
            for (std::size_t i = 0; i < items.size(); ++i)
                if (items[i].self && items[i].self->world == world && items[i].self->drawIndex == *parent)
                {
                    if (found)
                    {
                        out.end = EndOfChain::Ambiguous;
                        return out;
                    }
                    found = i;
                }
            if (!found)
            {
                out.end = EndOfChain::Missing;
                return out;
            }
            if (seen[*found])
            {
                out.end = EndOfChain::Cycle;
                return out;
            }
            seen[*found] = true;
            out.items.push_back(*found);
            child = *found;
        }
        return out;
    }

    // Only a complete eligible chain appears nested. Every unusable/missing/cyclic row stays visible as a root.
    inline std::vector<Row> Arrange(const std::vector<Item>& items)
    {
        namespace Graph = Components::StockAssemblyGraph;
        const Graph::Index graph(items);
        std::vector<std::vector<std::size_t>> children(items.size());
        std::vector<std::optional<std::size_t>> parents(items.size());
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            const auto& item = items[i];
            if (!item.self || !item.parentIndex)
                continue;
            const auto chain = graph.Walk(*item.self, item.parentIndex);
            if (chain.end != Graph::End::Root || chain.items.empty())
                continue;
            parents[i] = chain.items.front();
            children[*parents[i]].push_back(i);
        }
        std::vector<Row> rows;
        std::vector<std::pair<std::size_t, std::size_t>> stack;
        rows.reserve(items.size());
        stack.reserve(items.size());
        for (std::size_t i = items.size(); i-- > 0;)
            if (!parents[i])
                stack.emplace_back(i, 0);
        while (!stack.empty())
        {
            const auto [i, depth] = stack.back();
            stack.pop_back();
            rows.push_back({i, parents[i], children[i].size(), !parents[i] && items[i].parentIndex.has_value(), depth});
            for (auto it = children[i].rbegin(); it != children[i].rend(); ++it)
                stack.emplace_back(*it, depth + 1);
        }
        return rows;
    }
    struct Visibility
    {
        bool active;
        bool hidden;
    };

    // Visibility in the presentation only. The runtime uses the same eligibility rule:
    // a binding is ignored (including inherited hiding) when any ancestor's bar is inactive.
    inline std::vector<bool> HiddenByAncestor(const std::vector<Row>& tree, const std::vector<Visibility>& state)
    {
        if (tree.size() != state.size())
            return {};
        std::vector<Visibility> chain(state.size());
        std::vector<bool> hidden(state.size());
        for (const auto& row : tree)
        {
            const auto parent = row.parent ? chain[*row.parent] : Visibility{true, false};
            hidden[row.item] = state[row.item].active && parent.active && parent.hidden;
            chain[row.item] = {state[row.item].active && parent.active, state[row.item].hidden || hidden[row.item]};
        }
        return hidden;
    }

    // The arranged parents already exclude invalid, cyclic or conflicting bindings.
    // Reveal exactly the row's actual ancestors, not other branches or guessed models.
    inline std::vector<std::size_t> RevealPath(const std::vector<Row>& tree, std::size_t item)
    {
        std::vector<const Row*> byItem(tree.size());
        for (const auto& row : tree)
            byItem[row.item] = &row;
        std::vector<std::size_t> ancestors;
        for (auto* row = item < byItem.size() ? byItem[item] : nullptr; row && row->parent;
             row = byItem[*row->parent])
            ancestors.push_back(*row->parent);
        return ancestors;
    }
}  // namespace IWXMVM::UI::StockSceneHierarchy
