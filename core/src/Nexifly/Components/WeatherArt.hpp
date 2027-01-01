#pragma once
// Optional authored weather art, not a modification to stock game FX materials.
#include "Components/TextureLogic.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string_view>
#include <d3d11.h>
#include <wrl/client.h>

namespace IWXMVM::Components::WeatherArt
{
    constexpr std::uint32_t MaxSide = 1024;
    constexpr std::size_t MaxFileBytes = 6 * 1024 * 1024;
    constexpr unsigned MaxLevels = 11;

    inline bool ValidMap(std::string_view s)
    {
        if (s.empty() || s.size() > 64) return false;
        for (const auto ch : s)
            if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_'))
                return false;
        if (s == "con" || s == "nul" || s == "aux" || s == "prn" ||
            (s.size()==4 && (s.starts_with("com") || s.starts_with("lpt")) && s.back()>='0' && s.back()<='9'))
            return false;
        return true;
    }

    struct View
    {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture;
        UINT side = 0;
    };
    inline std::uint32_t Word(std::span<const std::uint8_t> b, std::size_t i)
    {
        return std::uint32_t(b[i]) | (std::uint32_t(b[i+1]) << 8u) | (std::uint32_t(b[i+2]) << 16u) |
               (std::uint32_t(b[i+3]) << 24u);
    }

    // Limit metadata before asking the shared DDS reader to traverse its mip chain. These are
    // square material masks, not cubemaps, arrays, volumes or arbitrary images.
    inline View FromBytes(ID3D11Device* device, std::span<const std::uint8_t> b)
    {
        if (!device || b.size()<128 || b.size()>MaxFileBytes || Word(b,76)!=32 ||
            Word(b,112)!=0 || Word(b,24)>1 || Word(b,28)>MaxLevels) return {};
        const auto info = TextureLogic::ParseDdsHeader(b.first(128), b.size());
        if (!info || !info->complete || info->width!=info->height || info->width>MaxSide ||
            info->levels!=TextureLogic::GetLevelCount(info->width,info->height)) return {};
        const bool bc3 = info->format==TextureLogic::FORMAT_DXT5;
        if (!bc3 && (info->format!=0 || Word(b,96)!=0x0000ff00u || Word(b,100)!=0xffu ||
                     (Word(b,80)&0x41)!=0x41)) return {};
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=desc.Height=info->width;
        desc.MipLevels=info->levels; desc.ArraySize=1; desc.SampleDesc.Count=1;
        desc.Format=bc3 ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage=D3D11_USAGE_IMMUTABLE; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        if (bc3 && (desc.Width % 4 != 0)) return {};
        std::array<D3D11_SUBRESOURCE_DATA,MaxLevels> levels{};
        std::size_t off=info->dataOffset;
        for (UINT i=0, side=desc.Width; i<desc.MipLevels; ++i, side=std::max(1u,side/2))
        {
            const UINT pitch=bc3 ? ((side+3)/4)*16 : side*4;
            const UINT count=pitch*(bc3 ? (side+3)/4 : side);
            if (off>b.size() || count>b.size()-off) return {};
            levels[i]={b.data()+off,pitch,count};
            off+=count;
        }
        if (off!=b.size()) return {};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        View view;
        if (FAILED(device->CreateTexture2D(&desc,levels.data(),texture.GetAddressOf())) ||
            FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,view.texture.GetAddressOf()))) return {};
        view.side=desc.Width;
        return view;
    }

    enum class LoadState { Missing, Invalid, Loaded };
    inline LoadState Load(const std::filesystem::path& root, std::string_view map, bool round,
                          ID3D11Device* device, View& result)
    {
        result={};
        if (!ValidMap(map)) return LoadState::Missing;
        const auto file=root/std::string(map)/(round ? L"round.dds" : L"streak.dds");
        std::error_code ec;
        const auto size=std::filesystem::file_size(file,ec);
        if (ec) return LoadState::Missing;
        if (size<128 || size>MaxFileBytes) return LoadState::Invalid;
        std::ifstream in(file,std::ios::binary);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        if (!in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())) ||
            in.peek()!=std::char_traits<char>::eof()) return LoadState::Invalid;
        result=FromBytes(device,bytes);
        return result.texture ? LoadState::Loaded : LoadState::Invalid;
    }
}

