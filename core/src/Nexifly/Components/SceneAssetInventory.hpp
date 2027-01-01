#pragma once
#include "Nexifly/Components/SessionDiagnostics.hpp"
#include "Types/Actor.hpp"

#include <nlohmann/json.hpp>
#include <map>
#include <string_view>
#include <tuple>

namespace IWXMVM::Components::SceneAssetInventory
{
    using SessionDiagnostics::Asset;
    using SessionDiagnostics::Findings;
    enum class Source { Absolute, BesideFilm, ResidentProp, CurrentClip };
    enum class Status { Ready, Missing, Unchecked };
    inline bool SupportedExtension(Asset asset, Source source, std::wstring_view ext)
    {
        const auto same = [&](std::wstring_view expected) {
            if (ext.size() != expected.size()) return false;
            for (std::size_t i = 0; i < ext.size(); ++i)
            {
                const auto c = ext[i];
                if ((c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c) != expected[i])
                    return false;
            }
            return true;
        };
        if (asset == Asset::Prop && source == Source::BesideFilm)
            return same(L".obj") || same(L".semodel");
        if (asset == Asset::Dds && source == Source::Absolute)
            return same(L".dds");
        // Imported images use the local WIC codecs. Metadata is not a decoding check.
        return true;
    }
    struct Request
    {
        Asset kind;
        Source source;
        std::string ref;
    };
    struct Inventory
    {
        Findings findings;
        std::vector<Request> references;
        unsigned visited = 0;
        bool Observe(Asset kind, Source source, std::string_view value)
        {
            if (++visited > 2048)
            {
                findings.incomplete = true;
                return false;
            }
            if (value.empty())
                return true;
            if (!findings.Next())
                return false;
            if (value.size() > 4096)
                findings.Add(kind, value, SessionDiagnostics::FindingStatus::Unchecked);
            else
                references.push_back({kind, source, std::string(value)});
            return true;
        }

        template<class Probe>
        Findings Check(Probe probe) &&
        {
            // Avoid repeating identical reference/interpretation checks, including missing paths.
            std::map<std::tuple<Asset, Source, std::string_view>, Status> checked;
            for (const auto& item : references)
            {
                const auto [entry, inserted] = checked.try_emplace({item.kind, item.source, item.ref});
                if (inserted)
                    entry->second = probe(item);
                const auto result = entry->second;
                if (result != Status::Ready)
                    findings.Add(item.kind, item.ref, result == Status::Missing ? SessionDiagnostics::FindingStatus::Missing
                                                                             : SessionDiagnostics::FindingStatus::Unchecked);
            }
            return std::move(findings);
        }
    };

    inline void CollectActors(Inventory& report, const std::vector<Types::Actor>& actors)
    {
        const auto clip = [&](const std::string& name) { return report.Observe(Asset::Clip, Source::CurrentClip, name); };
        for (const auto& actor : actors)
        {
            if (++report.visited > 2048) { report.findings.incomplete = true; return; }
            if (const auto& prop = actor.placedProp)
            {
                if (prop->IsImage())
                {
                    if (!report.Observe(Asset::Prop, Source::Absolute, prop->image)) return;
                }
                else if (!prop->externalObj.empty())
                {
                    if (!report.Observe(Asset::Prop, Source::BesideFilm, prop->externalObj)) return;
                }
                else if (!report.Observe(Asset::NativeProp, Source::ResidentProp, prop->model)) return;
                for (const auto& [_, texture] : prop->materialTextures)
                    if (!report.Observe(Asset::Dds, Source::BesideFilm, texture)) return;
                for (const auto& [_, normal] : prop->materialNormals)
                    if (!report.Observe(Asset::Dds, Source::BesideFilm,
                          normal.second > 0.f ? std::string_view(normal.first) : std::string_view{})) return;
                if (!clip(prop->baseClip) || !clip(prop->upperClip)) return;
            }
            for (const auto& part : actor.props)
                if (!report.Observe(Asset::NativeProp, Source::ResidentProp, part.model)) return;
            for (const auto& part : actor.clips)
                if (!clip(part.animation)) return;
            for (const auto& face : actor.faceClips)
                if (!clip(face.animation)) return;
            if (actor.upperBodyOverlay && !clip(actor.upperBodyOverlay->animation)) return;
            if (!clip(actor.lowerBodyAnimation)) return;
        }
    }

    inline void CollectWorld(Inventory& report, const nlohmann::json& world, std::string_view prefix)
    {
        if (report.findings.incomplete && report.visited > 2048) return;
        if (const auto slots = world.find("slots"); slots != world.end() && slots->is_array())
            for (const auto& row : *slots)
            {
                if (++report.visited > 2048) { report.findings.incomplete = true; return; }
                if (!row.is_object()) continue;
                const auto field = row.find("replacement");
                if (field == row.end() || !field->is_string()) continue;
                const auto& ref = field->get_ref<const std::string&>();
                if (ref.starts_with(prefix) && !report.Observe(Asset::Dds, Source::Absolute, std::string_view(ref).substr(prefix.size())))
                    return;
            }
    }
}
