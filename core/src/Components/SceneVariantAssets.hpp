#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <nlohmann/json.hpp>

namespace IWXMVM::Components::SceneVariantAssets
{
    enum class Kind { NativeModel, RelativeFile, AbsoluteFile };
    enum class State { Ready, Missing, Unverified, Budget };
    struct Problem
    {
        State state;
        Kind kind;
        std::string reference;
    };
    inline constexpr std::size_t MaxUnique = 512;

    // Keep this independent of the renderer and filesystem. It consumes the same canonical slot document
    // the editor will publish and visits only resources used by the destination presentation.
    template<class Probe>
    std::optional<Problem> Check(const nlohmann::json& root, Probe probe)
    {
        std::set<std::pair<Kind, std::string>> seen;
        const auto require = [&](Kind kind, const std::string& ref) -> std::optional<Problem> {
            if (ref.empty()) return Problem{State::Missing, kind, {}};
            if (seen.contains({kind, ref})) return {};
            if (seen.size() == MaxUnique) return Problem{State::Budget, kind, {}};
            seen.emplace(kind, ref);
            const auto status = probe(kind, ref);
            if (status == State::Ready) return {};
            return Problem{status, kind, ref};
        };
        for (const auto& row : root.at("actors"))
        {
            const auto& prop = row.at("placedProp");
            const auto image = prop.value("image", std::string{});
            const auto model = prop.value("externalObj", std::string{});
            if (auto problem = !image.empty() ? require(Kind::AbsoluteFile, image)
                               : !model.empty() ? require(Kind::RelativeFile, model)
                               : require(Kind::NativeModel, prop.value("model", std::string{})))
                return problem;
            if (const auto slots = prop.find("materialTextures"); slots != prop.end())
                for (const auto& value : *slots)
                    if (auto problem = require(Kind::RelativeFile, value.get_ref<const std::string&>()))
                        return problem;
            if (const auto slots = prop.find("materialNormals"); slots != prop.end())
                for (const auto& value : *slots)
                {
                    const auto& reference = value.at(0).get_ref<const std::string&>();
                    if (!reference.empty() && value.at(1).get<float>() > 0.f)
                        if (auto problem = require(Kind::RelativeFile, reference))
                            return problem;
                }
        }
        const auto& world = root.at("worldMaterials");
        if (const auto slots = world.find("slots"); slots != world.end())
            for (const auto& row : *slots)
            {
                const auto replacement = row.value("replacement", std::string{});
                if (replacement.starts_with("file:"))
                    if (auto problem = require(Kind::AbsoluteFile, replacement.substr(5)))
                        return problem;
            }
        return {};
    }
}
