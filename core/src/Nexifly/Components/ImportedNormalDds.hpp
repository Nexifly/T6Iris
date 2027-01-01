#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>

#include <dxgiformat.h>

namespace IWXMVM::Components::ImportedNormalDds
{
    constexpr std::uint32_t FourCC(char a, char b, char c, char d)
    {
        return std::uint32_t(a) | (std::uint32_t(b) << 8) | (std::uint32_t(c) << 16) | (std::uint32_t(d) << 24);
    }

    inline bool HasExtension(const std::filesystem::path& file)
    {
        const auto ext = file.extension().wstring();
        return ext.size() == 4 && ext[0] == L'.' && (ext[1] == L'd' || ext[1] == L'D') &&
               (ext[2] == L'd' || ext[2] == L'D') && (ext[3] == L's' || ext[3] == L'S');
    }

    struct Layout
    {
        DXGI_FORMAT format{};
        std::uint32_t width{}, height{}, rowBytes{}, topBytes{}, offset{};
    };

    // Native tangent-space XY only: no color DDS, guessed DXT5 swizzle, cube, array or volume.
    // Require a complete declared image; the current normal shader only samples its top mip.
    inline std::optional<Layout> ReadLayout(std::istream& file)
    {
        file.seekg(0, std::ios::end);
        const auto size = file.tellg();
        if (size < 128) return {};
        file.seekg(0);
        std::array<std::uint32_t, 32> header{};
        if (!file.read(reinterpret_cast<char*>(header.data()), sizeof(header))) return {};
        const auto width = header[4], height = header[3];
        if (header[0] != FourCC('D', 'D', 'S', ' ') || header[1] != 124 || header[19] != 32 ||
            !(header[20] & 4u) || header[28] != 0 || header[6] > 1 || !width || !height ||
            width > 16384 || height > 16384 || width % 4 || height % 4 ||
            std::uint64_t(width) * height > 16777216u)
            return {};

        DXGI_FORMAT format{};
        std::uint32_t offset = 128;
        switch (header[21])
        {
        case FourCC('A', 'T', 'I', '2'):
        case FourCC('B', 'C', '5', 'U'): format = DXGI_FORMAT_BC5_UNORM; break;
        case FourCC('B', 'C', '5', 'S'): format = DXGI_FORMAT_BC5_SNORM; break;
        case FourCC('D', 'X', '1', '0'):
        {
            std::array<std::uint32_t, 5> extra{};
            if (!file.read(reinterpret_cast<char*>(extra.data()), sizeof(extra)) ||
                (extra[0] != DXGI_FORMAT_BC5_UNORM && extra[0] != DXGI_FORMAT_BC5_SNORM) ||
                extra[1] != 3u || extra[2] != 0 || extra[3] != 1) // TEXTURE2D, not a cube/array
                return {};
            format = static_cast<DXGI_FORMAT>(extra[0]);
            offset += sizeof(extra);
            break;
        }
        default: return {};
        }

        auto w = width, h = height;
        const auto mipCount = (std::max)(1u, header[7]);
        std::uint64_t end = offset;
        for (std::uint32_t mip = 0; mip < mipCount; ++mip)
        {
            end += std::uint64_t((w + 3) / 4) * ((h + 3) / 4) * 16;
            if (mip + 1 < mipCount && w == 1 && h == 1) return {};
            w = (std::max)(w / 2, 1u);
            h = (std::max)(h / 2, 1u);
        }
        if (static_cast<std::streamoff>(size) < static_cast<std::streamoff>(end)) return {};
        return Layout{format, width, height, width / 4 * 16, width / 4 * (height / 4) * 16, offset};
    }

    inline bool IsSupported(const std::filesystem::path& file)
    {
        std::ifstream input(file, std::ios::binary);
        return ReadLayout(input).has_value();
    }
}
