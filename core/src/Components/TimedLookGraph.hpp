#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace IWXMVM::Components::TimedLookGraph
{
    inline constexpr char EFFECT[] = "Effect Graph";
    inline constexpr std::size_t MAX_NODES = 8;
    enum class Kind { Ramp = 1, Shine, ScreenFog };

    constexpr const char* Name(Kind kind)
    {
        switch (kind)
        {
            case Kind::Ramp: return "Amount ramp";
            case Kind::Shine: return "Shine";
            case Kind::ScreenFog: return "Screen fog";
        }
        return "Unknown";
    }

    struct Node
    {
        unsigned id{};
        Kind kind{};
        unsigned input{}, driver{}; // 0: previous Look is base, amount signal is a constant 1
        std::array<float, 3> controls{};
        bool operator==(const Node&) const = default;
    };
    struct Graph
    {
        unsigned output{};
        std::array<Node, MAX_NODES> nodes{};
        std::size_t count{};
    };

    inline const Node* Find(const Graph& graph, unsigned id)
    {
        for (std::size_t i = 0; id && i < std::min(graph.count, graph.nodes.size()); ++i)
            if (graph.nodes[i].id == id) return &graph.nodes[i];
        return nullptr;
    }

    constexpr bool IsEffect(Kind kind) { return kind == Kind::Shine || kind == Kind::ScreenFog; }

    inline bool Connectable(const Graph& graph, const Node& node, unsigned next, bool driver)
    {
        if (!IsEffect(node.kind))
            return false;
        if (next == 0)
            return true;
        const auto* source = Find(graph, next);
        if (!source)
            return false;
        if (driver)
            return source->kind == Kind::Ramp;
        // Look ports compose in order; a single upstream path per node makes dependency traversal bounded.
        for (std::size_t hops = 0; source && hops < MAX_NODES; ++hops)
        {
            if (!IsEffect(source->kind) || source->id == node.id)
                return false;
            if (!source->input)
                return true;
            source = Find(graph, source->input);
        }
        return false;
    }

    inline bool Between(float value, float min, float max)
    {
        return std::isfinite(value) && value >= min && value <= max;
    }

    inline bool Valid(const Graph& graph)
    {
        if (graph.count == 0 || graph.count > MAX_NODES)
            return false;
        const auto* output = Find(graph, graph.output);
        if (!output || !IsEffect(output->kind))
            return false;
        for (std::size_t i = 0; i < graph.count; ++i)
        {
            const auto& node = graph.nodes[i];
            if (!node.id || node.id > MAX_NODES || Find(graph, node.id) != &node)
                return false;
            const auto& v = node.controls;
            if (node.kind == Kind::Ramp)
            {
                if (node.input || node.driver || !Between(v[0], 0, 1) || !Between(v[1], 0, 1) || v[2] != 0.0f)
                    return false;
            }
            else if (!Connectable(graph, node, node.input, false) || !Connectable(graph, node, node.driver, true))
                return false;
            else if (node.kind == Kind::Shine && (!Between(v[0], 0, 2) || !Between(v[1], 0, 1) || v[2] != 0.0f))
                return false;
            else if (node.kind == Kind::ScreenFog && (!Between(v[0], 0, 5) || !Between(v[1], 50, 3000) ||
                                                     !Between(v[2], -1500, 1500)))
                return false;
        }
        return true;
    }

    inline bool Add(Graph& graph, Kind kind)
    {
        if (graph.count >= MAX_NODES || (!IsEffect(kind) && kind != Kind::Ramp))
            return false;
        unsigned id = 1;
        while (Find(graph, id))
            ++id;
        const auto controls = kind == Kind::Ramp ? std::array{0.0f, 1.0f, 0.0f} :
                              kind == Kind::Shine ? std::array{0.8f, 0.45f, 0.0f} :
                                                   std::array{0.6f, 500.0f, 0.0f};
        graph.nodes[graph.count++] = {id, kind, IsEffect(kind) ? graph.output : 0u, 0u, controls};
        if (IsEffect(kind)) graph.output = id;
        return true;
    }

    inline bool Remove(Graph& graph, unsigned id)
    {
        const auto* node = Find(graph, id);
        if (!node || graph.count > MAX_NODES)
            return false;
        const auto upstream = node->input;
        const auto index = static_cast<std::size_t>(node - graph.nodes.data());
        for (std::size_t i = index + 1; i < graph.count; ++i)
            graph.nodes[i - 1] = graph.nodes[i];
        graph.nodes[--graph.count] = {};
        for (std::size_t i = 0; i < graph.count; ++i)
        {
            if (graph.nodes[i].input == id) graph.nodes[i].input = upstream;
            if (graph.nodes[i].driver == id) graph.nodes[i].driver = 0;
        }
        if (graph.output == id)
        {
            graph.output = upstream;
            if (!upstream)
                for (std::size_t i = 0; i < graph.count; ++i)
                    if (IsEffect(graph.nodes[i].kind))
                    {
                        graph.output = graph.nodes[i].id;
                        break;
                    }
        }
        return true;
    }

    inline Graph Starter()
    {
        Graph graph;
        Add(graph, Kind::Ramp);
        Add(graph, Kind::Shine);
        graph.nodes[1].driver = graph.nodes[0].id;
        Add(graph, Kind::ScreenFog);
        graph.nodes[2].driver = graph.nodes[0].id;
        return graph;
    }

    struct Look
    {
        float shine, gloss, fog, height, level;
        bool operator==(const Look&) const = default;
    };

    inline std::optional<Look> Evaluate(const Graph& graph, Look base, std::uint32_t tick,
                                        std::uint32_t start, std::uint32_t end, float weight)
    {
        if (!Valid(graph) || !Between(weight, 0, 1) || end <= start)
            return std::nullopt;
        if (tick < start || tick >= end || weight == 0.0f)
            return base;
        const float progress = static_cast<float>(tick - start) / static_cast<float>(end - start);
        std::array<const Node*, MAX_NODES> path{};
        std::size_t count = 0;
        for (auto* item = Find(graph, graph.output); item; item = Find(graph, item->input))
            path[count++] = item;
        while (count)
        {
            const auto& node = *path[--count];
            const auto* driver = Find(graph, node.driver);
            const auto amount = weight * (driver ? std::lerp(driver->controls[0], driver->controls[1], progress) : 1.0f);
            const auto& v = node.controls;
            if (node.kind == Kind::Shine)
            {
                base.shine = std::lerp(base.shine, v[0], amount);
                base.gloss = std::lerp(base.gloss, v[1], amount);
            }
            else
            {
                base.fog = std::lerp(base.fog, v[0], amount);
                base.height = std::lerp(base.height, v[1], amount);
                base.level = std::lerp(base.level, v[2], amount);
            }
        }
        return base;
    }

    template<class Json> bool IsLayer(const Json& row)
    {
        const auto kind = row.find("effect");
        return row.is_object() && kind != row.end() && kind->is_string() && *kind == EFFECT;
    }

    template<class Json> Json Write(const Graph& graph)
    {
        auto nodes = Json::array();
        for (std::size_t i = 0; i < std::min(graph.count, graph.nodes.size()); ++i)
        {
            const auto& node = graph.nodes[i];
            nodes.push_back({{"id", node.id}, {"kind", static_cast<unsigned>(node.kind)}, {"input", node.input},
                             {"driver", node.driver}, {"values", node.controls}});
        }
        return {{"version", 1u}, {"output", graph.output}, {"nodes", std::move(nodes)}};
    }

    template<class Json> std::optional<Graph> Read(const Json& row)
    {
        if (!IsLayer(row) || !row.contains("graph"))
            return std::nullopt;
        const auto& data = row["graph"];
        if (!data.is_object() || data.size() != 3 || !data.contains("version") || !data["version"].is_number_integer() ||
            data["version"] != 1 || !data.contains("nodes") || !data["nodes"].is_array() || data["nodes"].size() > MAX_NODES)
            return std::nullopt;
        const auto integer = [](const Json& record, const char* key, unsigned limit) -> std::optional<unsigned> {
            const auto it = record.find(key);
            if (it == record.end() || !it->is_number_integer())
                return std::nullopt;
            const auto value = it->template get<double>();
            return value >= 0 && value <= limit ? std::optional{static_cast<unsigned>(value)} : std::nullopt;
        };
        const auto output = integer(data, "output", MAX_NODES);
        if (!output)
            return std::nullopt;
        Graph graph;
        graph.output = *output;
        for (const auto& item : data["nodes"])
        {
            if (!item.is_object() || item.size() != 5 || !item.contains("values") || !item["values"].is_array() ||
                item["values"].size() != 3 ||
                !std::ranges::all_of(item["values"], [](const auto& value) { return value.is_number(); }))
                return std::nullopt;
            const auto id = integer(item, "id", MAX_NODES), kind = integer(item, "kind", 3u),
                       input = integer(item, "input", MAX_NODES), driver = integer(item, "driver", MAX_NODES);
            if (!id || !kind || !input || !driver)
                return std::nullopt;
            graph.nodes[graph.count++] = {*id, static_cast<Kind>(*kind), *input, *driver,
                                          item["values"].template get<std::array<float, 3>>()};
        }
        return Valid(graph) ? std::optional{graph} : std::nullopt;
    }
}
