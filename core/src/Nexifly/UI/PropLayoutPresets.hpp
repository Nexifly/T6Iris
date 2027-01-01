#pragma once
#include "PropArray.hpp"
#include "Nexifly/UI/Components/ActorPresetNaming.hpp"
#include <limits>
#include <filesystem>
#include <fstream>
#include <string>
#include <nlohmann/json.hpp>

namespace IWXMVM::UI::PropLayoutPresets
{
    using Json = nlohmann::json;
    using Options = PropArray::Options;
    using Shape = PropArray::Shape;
    using Axis = PropArray::Axis;
    constexpr int Version = 1;
    constexpr std::size_t MaxPresets = 48, MaxPath = 128;
    struct Layout { Options options; std::vector<glm::vec3> offsets; };

    // A loaded guide is only a preview in the inspector that loaded it.
    // IDs can be reused after a demo change; the replay epoch is part of the owner.
    struct Preview
    {
        std::optional<std::uint32_t> owner;
        std::uint32_t epoch = 0;
        int lastFrame = -1;
        bool drawn = false;
        std::vector<glm::vec3> actorPath;

        bool Visit(std::uint32_t id, std::uint32_t loadedEpoch, int frame)
        {
            const bool changed = owner != id || epoch != loadedEpoch || lastFrame < 0 ||
                                 frame < lastFrame || lastFrame < frame - 1;
            if (changed) Clear();
            owner = id;
            epoch = loadedEpoch;
            lastFrame = frame;
            return changed;
        }

        bool Clear()
        {
            const bool wasDrawn = drawn;
            drawn = false;
            actorPath.clear();
            return wasDrawn;
        }
    };
    inline bool Bounded(glm::vec3 p)
    {
        return ScatterGuide::Finite(p) && std::abs(p.x) <= 1e6f && std::abs(p.y) <= 1e6f && std::abs(p.z) <= 1e6f;
    }
    inline bool Valid(const Layout& p)
    {
        const auto& o = p.options;
        const auto in = [](float v,float min,float max){return std::isfinite(v) && v>=min && v<=max;};
        if (int(o.shape)<0 || int(o.shape)>int(Shape::DrawnPath) || int(o.axis)<0 || int(o.axis)>int(Axis::Bearing) ||
            o.count<1 || o.count>PropArray::MAX_COPIES || !in(o.spacing,1,4096) || !in(o.bearing,-180,180) ||
            !in(o.variation,0,.9f) || !in(o.separation,0,4096) || !in(o.halfWidth,0,4096) ||
            !in(o.pathMinSpacing,0,4096)) return false;
        if (o.shape != Shape::Path && o.shape != Shape::DrawnPath) return p.offsets.empty();
        if (p.offsets.size()<2 || p.offsets.size()>(o.shape==Shape::Path?MaxPath:ScatterGuide::MaxKnots)) return false;
        if (!std::all_of(p.offsets.begin(),p.offsets.end(),Bounded)) return false;
        const auto samples = PropArray::Generate(o,p.offsets);
        return samples.size()==static_cast<std::size_t>(o.count) &&
               (o.shape != Shape::DrawnPath || PropArray::InspectPathSpacing(samples, o.pathMinSpacing).conflicts == 0);
    }
    // For hand-drawn paths the entire guide is stored RELATIVE to the selected prop.
    // For actor paths Generate already translates relative to the first knot. No map or actor IDs.
    inline std::optional<Layout> Snapshot(Options o,const std::vector<glm::vec3>& points,glm::vec3 propOrigin)
    {
        Layout p{o,{}};
        if (o.shape==Shape::DrawnPath || o.shape==Shape::Path)
        {
            if (points.size()<2 || points.size()>(o.shape==Shape::DrawnPath?ScatterGuide::MaxKnots:MaxPath)) return {};
            const auto anchor=o.shape==Shape::DrawnPath?propOrigin:points.front();
            if (!Bounded(anchor)) return {};
            for (auto knot:points) p.offsets.push_back(knot-anchor);
        }
        return Valid(p)?std::optional{p}:std::nullopt;
    }
    inline std::optional<std::vector<glm::vec3>> GuideAt(const Layout& p,glm::vec3 propOrigin)
    {
        if (!Bounded(propOrigin) || !Valid(p)) return {};
        auto points=p.offsets;
        if (p.options.shape==Shape::DrawnPath) for (auto& knot:points)
        {
            knot+=propOrigin;
            if (!Bounded(knot)) return {};
        }
        return points;
    }

    inline Json Encode(const Layout& p)
    {
        const auto& o=p.options;
        Json knots=Json::array();
        for (auto v:p.offsets) knots.push_back({v.x,v.y,v.z});
        Json entry = {{"version",Version},{"pattern",int(o.shape)},{"axis",int(o.axis)},{"count",o.count},
                {"spacing",o.spacing},{"bearing",o.bearing},{"variation",o.variation},{"seed",o.seed},
                {"orient",o.orient},{"ground",o.ground},{"separation",o.separation},{"sideSpread",o.halfWidth},
                {"relativeKnots",std::move(knots)}};
        // Optional v1 extension. Do not change existing serialized layouts when unused.
        if (o.shape == Shape::DrawnPath && o.pathMinSpacing != 0.f)
            entry["pathMinSpacing"] = o.pathMinSpacing;
        return entry;
    }
    inline std::optional<Layout> Decode(const Json& j)
    {
        if(!j.is_object()) return {};
        auto integer=[&](const char* k)->std::optional<int>{
            auto i=j.find(k);
            if (i==j.end() || !i->is_number_integer()) return {};
            if (i->is_number_unsigned() && i->get<std::uint64_t>()>std::uint64_t(std::numeric_limits<int>::max())) return {};
            const auto n=i->get<std::int64_t>();
            if(n<std::numeric_limits<int>::min() || n>std::numeric_limits<int>::max()) return {};
            return static_cast<int>(n);
        };
        const auto version=integer("version"), shape=integer("pattern"),axis=integer("axis"),
                   count=integer("count"),seed=integer("seed");
        if(version!=Version || !shape || !axis || !count || !seed) return {};
        for(auto k:{"spacing","bearing","variation","separation","sideSpread"})
            if (!j.contains(k) || !j.at(k).is_number()) return {};
        for(auto k:{"orient","ground"}) if (!j.contains(k) || !j.at(k).is_boolean()) return {};
        const auto it=j.find("relativeKnots");
        if(it==j.end() || !it->is_array() || it->size()>MaxPath) return {};
        Layout p;
        auto& o=p.options;
        o.shape=static_cast<Shape>(*shape); o.axis=static_cast<Axis>(*axis); o.count=*count; o.seed=*seed;
        o.spacing=j.at("spacing").get<float>(); o.bearing=j.at("bearing").get<float>();
        o.variation=j.at("variation").get<float>(); o.separation=j.at("separation").get<float>();
        o.halfWidth=j.at("sideSpread").get<float>(); o.orient=j.at("orient").get<bool>(); o.ground=j.at("ground").get<bool>();
        if (const auto spacing = j.find("pathMinSpacing"); spacing != j.end())
        {
            if (o.shape != Shape::DrawnPath || !spacing->is_number()) return {};
            o.pathMinSpacing = spacing->get<float>();
        }
        for(const auto& knot:*it)
        {
            if(!knot.is_array() || knot.size()!=3 || !knot[0].is_number() || !knot[1].is_number() || !knot[2].is_number()) return {};
            p.offsets.emplace_back(knot[0].get<float>(),knot[1].get<float>(),knot[2].get<float>());
        }
        return Valid(p)?std::optional{p}:std::nullopt;
    }
    inline Json ReadFile(const std::filesystem::path& path)
    {
        if (!std::filesystem::exists(path)) return Json::object();
        if (std::filesystem::file_size(path) > 1024u*1024u) throw std::runtime_error("Oversized prop layout library");
        std::ifstream stream(path,std::ios::binary);
        const auto doc=Json::parse(stream);
        if (!doc.is_object() || !doc.contains("version") || !doc.at("version").is_number_integer() ||
            doc.at("version") != Version || !doc.contains("saved") || !doc.at("saved").is_object() ||
            doc.at("saved").size()>MaxPresets) throw std::runtime_error("Unknown prop layout library");
        for (const auto& [key,value] : doc.at("saved").items())
            if (!ActorPresetNaming::Valid(key) || !Decode(value)) throw std::runtime_error("Invalid saved prop layout");
        return doc.at("saved");
    }

    // Caller serializes the read/modify/write across processes; never overwrite somebody else's edit to this name.
    // Unrelated names come from disk, not the snapshot left open in our menu. Cache changes after successful I/O.
    template<class Writer>
    inline const char* CommitFile(const std::filesystem::path& path, Json& seen, const std::string& key,
                                  const std::optional<Json>& replacement, Writer write)
    {
        if (!ActorPresetNaming::Valid(key) || !seen.is_object() || (replacement && !Decode(*replacement)))
            return "Invalid layout.";
        auto bank=ReadFile(path);
        const auto old=seen.find(key), fresh=bank.find(key);
        if ((old==seen.end()) != (fresh==bank.end()) || (old!=seen.end() && *old!=*fresh))
        {
            seen.swap(bank);
            return "This preset changed in another editor. Review the refreshed list.";
        }
        if (replacement)
        {
            if (!bank.contains(key) && bank.size()>=MaxPresets) return "Preset library is full.";
            bank[key]=*replacement;
        }
        else bank.erase(key);
        write(path, Json{{"version",Version},{"saved",bank}});
        seen.swap(bank);
        return nullptr;
    }

}
