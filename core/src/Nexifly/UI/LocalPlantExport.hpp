#pragma once

#include "Components/ExternalMesh.hpp"
#include "Components/ExternalPropPath.hpp"
#include "Nexifly/UI/NativeFoliageBrush.hpp"

#include <array>
#include <fstream>
#include <map>
#include <string_view>
#include <system_error>

namespace IWXMVM::UI::LocalPlantExport
{
    enum class Source { Unavailable, ThisMap, Loaded };

    inline Source SourceFor(const std::string& name, const std::vector<std::string>& loaded,
                            const std::vector<std::string>& thisMap)
    {
        if (!std::binary_search(loaded.begin(), loaded.end(), name))
            return Source::Unavailable; // a stale map zone name is not a loaded model
        return std::binary_search(thisMap.begin(), thisMap.end(), name) ? Source::ThisMap : Source::Loaded;
    }

    inline const char* Label(Source source)
    {
        switch (source)
        {
            case Source::ThisMap: return "This map";
            case Source::Loaded: return "Loaded in this replay";
            default: return "Unavailable in this replay";
        }
    }

    inline bool FileKind(const std::filesystem::path& asset)
    {
        auto ext = asset.extension().generic_string();
        for (auto& c : ext)
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return ext == ".semodel";
    }

    struct Look
    {
        std::map<std::string, std::string> images;
        std::map<std::string, std::pair<std::string, float>> normals;
        const char* error = nullptr;
    };

    // Existing C2M exports can reference TGA even when the same export also contains
    // the paired PNG. Accept only that exact basename in the supplied model directory
    // or its ordinary sibling _images folder. Never scan for unrelated textures.
    inline std::optional<std::filesystem::path> PairedPng(const std::filesystem::path& model,
                                                           const std::filesystem::path& texture)
    {
        if (texture.empty())
            return {};
        auto ext = texture.extension().generic_string();
        for (auto& c : ext)
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (ext != ".png" && ext != ".tga")
            return {};
        std::error_code ec;
        const auto directory = std::filesystem::weakly_canonical(model.parent_path(), ec);
        if (ec || directory.empty())
            return {};
        auto png = texture;
        if (ext == ".tga") png.replace_extension(".png");
        const auto expected = png.lexically_normal();
        if (expected.parent_path() != model.parent_path().lexically_normal() &&
            expected.parent_path() != (model.parent_path() / ".." / "_images").lexically_normal())
            return {};
        const auto resolved = std::filesystem::canonical(expected, ec);
        if (ec || (resolved.parent_path() != directory &&
                   resolved.parent_path() != directory.parent_path() / "_images") ||
            !std::filesystem::is_regular_file(resolved, ec) || ec)
            return {};
        const auto bytes = std::filesystem::file_size(resolved, ec);
        if (ec || bytes > (32ull << 20))
            return {};
        std::array<unsigned char, 24> header{};
        std::ifstream image(resolved, std::ios::binary);
        if (!image.read(reinterpret_cast<char*>(header.data()), header.size()))
            return {};
        constexpr std::array<unsigned char, 16> need{
            137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82};
        if (!std::equal(need.begin(), need.end(), header.begin()))
            return {};
        const auto u32 = [&](int offset) {
            std::uint32_t out = 0;
            for (int i = 0; i < 4; ++i) out = (out << 8) | header[offset + i];
            return out;
        };
        const auto width = u32(16), height = u32(20);
        if (!width || !height || width > 16384 || height > 16384 || std::uint64_t(width) * height > 16777216)
            return {};
        return resolved;
    }

    inline Look Prepare(const std::filesystem::path& asset, const std::string& film,
                        const Components::ExternalMesh::Mesh& mesh)
    {
        const auto bad = [](const char* why) { Look out; out.error = why; return out; };
        if (film.empty() || !FileKind(asset) ||
            !NativeFoliageBrush::PlantName(Components::ExternalPropPath::Utf8(asset.stem())))
            return bad("Choose a local SEModel foliage export.");
        if (mesh.surfaces.empty() || mesh.surfaces.size() > 128 || mesh.materials.size() > 32)
            return bad("The export has no usable plant mesh or exceeds the import limit.");

        Look result;
        for (const auto& surface : mesh.surfaces)
        {
            if (surface.vertices.empty() || surface.material >= mesh.materials.size())
                return bad("The export has an invalid material slot.");
            const auto& material = mesh.materials[surface.material];
            if (material.name.empty() || material.name.size() > 512)
                return bad("The export has an invalid material name.");
            const auto png = PairedPng(asset, material.diffuseTexture);
            if (!png)
                return bad("A base color PNG is missing. Keep the model and its exported images together.");
            const auto image = Components::ExternalPropPath::Store(film, *png);
            const auto [found, added] = result.images.emplace(material.name, image);
            if (!added && found->second != image)
                return bad("The export has conflicting textures for one material.");
            if (!material.normalTexture.empty())
            {
                const auto normalPng = PairedPng(asset, material.normalTexture);
                if (!normalPng)
                    return bad("A normal map PNG is missing. Keep the model and its exported images together.");
                const auto value = std::pair{Components::ExternalPropPath::Store(film, *normalPng), 1.f};
                const auto [entry, inserted] = result.normals.emplace(material.name, value);
                if (!inserted && entry->second != value)
                    return bad("The export has conflicting textures for one material.");
            }
        }
        return result;
    }
}
