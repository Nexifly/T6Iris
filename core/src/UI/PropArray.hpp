#pragma once
#include <algorithm>
#include <array>
#include <span>
#include "ScatterGuide.hpp"
#include <cmath>
#include <vector>
#include <glm/glm.hpp>

namespace IWXMVM::UI::PropArray
{
    enum class Shape { Line, Ring, Path, Scatter, DrawnPath };
    enum class Axis { X, Y, Z, Bearing };
    constexpr int MAX_COPIES = 64;
    constexpr int SCATTER_TRIES_PER_COPY = 48;
    struct Options
    {
        Shape shape = Shape::Line;
        int count = 5;
        float spacing = 48.f;
        float bearing = 0.f;
        float variation = .2f;
        int seed = 1;
        bool orient = true;
        bool ground = false;
        Axis axis = Axis::Bearing;  // older callers that set bearing keep their original behavior
        float separation = 0.f;    // center-to-center floor-plane distance, including the source
        float halfWidth = 0.f;     // drawn path: horizontal scatter to either side of the guide
        float pathMinSpacing = 0.f; // Drawn path only: minimum horizontal distance between new centers.
        bool operator==(const Options&) const = default;
    };
    struct Sample { glm::vec3 offset; float yaw, scale; };

    struct PathSpacing
    {
        std::array<bool, MAX_COPIES> tooClose{};
        std::size_t conflicts = 0;
    };

    // Inspect the original deterministic samples without moving or dropping any of them.
    // This measures centers of the new copies, not model bounds or occupied map space.
    inline PathSpacing InspectPathSpacing(std::span<const Sample> samples, float minimum)
    {
        PathSpacing result;
        if (minimum == 0.f || samples.empty()) return result;
        if (!std::isfinite(minimum) || minimum < 0.f || minimum > 4096.f || samples.size() > MAX_COPIES)
        {
            result.conflicts = samples.size();
            result.tooClose.fill(true);
            return result;
        }
        const double squared = double(minimum) * minimum;
        for (std::size_t i = 0; i < samples.size(); ++i)
            for (std::size_t j = 0; j < i; ++j)
            {
                const auto& a = samples[i].offset;
                const auto& b = samples[j].offset;
                const double x = double(a.x) - b.x, y = double(a.y) - b.y;
                if (x * x + y * y < squared)
                    result.tooClose[i] = result.tooClose[j] = true;
            }
        result.conflicts = std::ranges::count(result.tooClose, true);
        return result;
    }

    inline std::vector<Sample> Generate(Options o, const std::vector<glm::vec3>& path)
    {
        std::vector<Sample> out;
        if (o.count < 1 || o.count > MAX_COPIES || !std::isfinite(o.spacing) || o.spacing <= 0 ||
            o.spacing > 4096 || !std::isfinite(o.bearing) || !std::isfinite(o.variation) ||
            !std::isfinite(o.separation) || o.separation < 0.f || o.separation > 4096.f) return out;
        const auto radial = [](float angle) {
            const float a = glm::radians(angle);
            return glm::vec3(std::cos(a), std::sin(a), 0.f);
        };
        unsigned state = static_cast<unsigned>(o.seed);
        auto random = [&] { state = state * 1664525u + 1013904223u; return float(state >> 8) / 16777216.f; };
        if (o.shape == Shape::DrawnPath)
        {
            if (path.size() < 2 || path.size() > ScatterGuide::MaxKnots ||
                !std::isfinite(o.halfWidth) || o.halfWidth < 0.f || o.halfWidth > 4096.f) return {};
            // Distance is measured along the line, not by knot index. Dense clicks in a bend
            // do not concentrate the trees there. Each copy occupies its own equal-length cell.
            std::vector<float> ends{0.f};
            for (std::size_t i = 1; i < path.size(); ++i)
            {
                const auto edge = path[i] - path[i - 1];
                const float span = glm::length(edge), xy = glm::length(glm::vec2(edge));
                if (!ScatterGuide::Finite(edge) || !std::isfinite(span) || !std::isfinite(xy) || xy < .25f) return {};
                const float end = ends.back() + span;
                if (!std::isfinite(end) || end <= ends.back()) return {};
                ends.push_back(end);
            }
            for (int i = 0; i < o.count; ++i)
            {
                const float at = ends.back() * ((float(i) + .5f) / float(o.count));
                const auto next = std::lower_bound(ends.begin() + 1, ends.end(), at);
                if (next == ends.end()) return {};
                const auto j = static_cast<std::size_t>(next - ends.begin());
                const auto edge = path[j] - path[j-1];
                const auto tangent = glm::normalize(glm::vec2(edge));
                const auto base = path[j-1] - path.front() + edge * ((at - ends[j-1]) / (ends[j] - ends[j-1]));
                const auto side = glm::vec3(-tangent.y, tangent.x, 0.f) * ((random() * 2.f - 1.f) * o.halfWidth);
                if (!ScatterGuide::Finite(base + side)) return {};
                out.push_back({base + side, o.orient ? glm::degrees(std::atan2(tangent.y, tangent.x)) : 0.f,
                               1.f + (2.f * random() - 1.f) * std::clamp(o.variation, 0.f, .9f)});
            }
            return out;
        }
        std::vector<float> distance;
        if (o.shape == Shape::Path)
        {
            if (path.size() < 2) return out;
            distance.push_back(0);
            for (std::size_t i = 1; i < path.size(); ++i)
                distance.push_back(distance.back() + glm::length(path[i]-path[i-1]));
            if (!std::isfinite(distance.back()) || distance.back() <= .001f) return out;
        }
        for (int i = 1; i <= o.count; ++i)
        {
            Sample sample{{0.f,0.f,0.f}, 0.f, 1.f};
            if (o.shape == Shape::Line)
            {
                const glm::vec3 axis = o.axis == Axis::X ? glm::vec3(1,0,0) : o.axis == Axis::Y ? glm::vec3(0,1,0)
                                         : o.axis == Axis::Z ? glm::vec3(0,0,1) : radial(o.bearing);
                sample.offset = axis * (o.spacing * i);
            }
            else if (o.shape == Shape::Ring)
            {
                sample.yaw = 360.f * i / (o.count + 1);
                sample.offset = (radial(o.bearing + sample.yaw) - radial(o.bearing)) * o.spacing;
            }
            else if (o.shape == Shape::Scatter)
            {
                // Bounded effort even for impossible density. The UI reports incomplete layouts and won't apply them.
                const float minimumSquared = o.separation * o.separation;
                bool placed = false;
                for (int attempt = 0; attempt < SCATTER_TRIES_PER_COPY; ++attempt)
                {
                    const auto angle = random() * 360.f;
                    sample.offset = radial(angle) * (o.spacing * std::sqrt(random()));
                    if (glm::dot(sample.offset, sample.offset) < minimumSquared) continue;
                    if (std::any_of(out.begin(), out.end(), [&](const Sample& previous) {
                        const auto gap = sample.offset - previous.offset;
                        return glm::dot(gap, gap) < minimumSquared;
                    })) continue;
                    placed = true;
                    break;
                }
                if (!placed) break;
                sample.yaw = random() * 360.f;
                sample.scale += (2.f * random() - 1.f) * std::clamp(o.variation,0.f,.9f);
            }
            else
            {
                const float at = distance.back() * (float(i) / o.count);
                auto next = std::lower_bound(distance.begin()+1, distance.end(), at);
                if (next == distance.end()) return {};
                const auto j = static_cast<std::size_t>(next - distance.begin());
                const auto d = path[j] - path[j-1];
                const auto span = distance[j] - distance[j-1];
                if (span <= 0) return {};
                sample.offset = path[j-1] - path.front() + d * ((at-distance[j-1])/span);
                sample.yaw = glm::degrees(std::atan2(d.y,d.x));
            }
            if (!o.orient) sample.yaw = 0;
            out.push_back(sample);
        }
        return out;
    }
}
