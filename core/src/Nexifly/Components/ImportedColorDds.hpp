#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>

namespace IWXMVM::Components
{
    // The WIC color-image path used by imported props accepts these legacy 2D formats.
    // Do not interpret a game-specific packed normal, cube or array as ordinary albedo.
    inline bool IsImportedColorDds(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto bytes = in.tellg();
        if (bytes < 128) return false;
        std::array<std::uint32_t, 32> header{};
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(header.data()), sizeof(header))) return false;
        const auto width = header[4], height = header[3], fourCC = header[21];
        if (header[0] != 0x20534444u || header[1] != 124 || header[19] != 32 ||
            (header[20] & 4u) == 0 || header[28] != 0 || header[6] > 1 ||
            !width || !height || width > 16384 || height > 16384 ||
            std::uint64_t(width) * height > 16777216) return false;
        const bool bc1 = fourCC == 0x31545844u;
        if (!bc1 && fourCC != 0x33545844u && fourCC != 0x35545844u) return false;
        const auto topLevel = std::uint64_t((width + 3) / 4) * ((height + 3) / 4) * (bc1 ? 8 : 16);
        return static_cast<std::streamoff>(bytes) >= static_cast<std::streamoff>(128 + topLevel);
    }
}
