#pragma once
// Optional top-of-cover grid, never read from the game. R16_SINT in world Z units;
// unknown tiles are distinct from an actual roof below zero.
#include "WeatherArt.hpp"
#include <bit>
#include <cstring>

namespace IWXMVM::Components::WeatherRoof
{
    constexpr unsigned MaxSide = 1024;
    constexpr unsigned Header = 100;
    constexpr short Unknown = -32768;
    struct Use
    {
        bool bind{};
        bool keepNonFallingParticles{};
    };
    // Ground coverage is an independent effect: a wet shot can have no falling
    // rain, and a scene can combine snow cover with rising embers.
    [[nodiscard]] inline constexpr Use Plan(bool ground, bool particles, float fallSpeed)
    {
        const bool falling = fallSpeed > 0.0f;
        return {ground || (particles && falling), !falling};
    }
    struct Grid
    {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture;
        unsigned width{}, height{}, step{};
        int originX{}, originY{};
    };
    inline std::uint32_t MapId(std::string_view map)
    {
        std::uint32_t id = 2166136261u;
        for (unsigned char c : map) id = (id ^ c) * 16777619u;
        return id;
    }
    inline Grid FromBytes(std::string_view map, ID3D11Device* device, std::span<const std::uint8_t> b)
    {
        if (!device || !WeatherArt::ValidMap(map) || b.size() < Header ||
            std::memcmp(b.data(),"IRISRF01",8) || WeatherArt::Word(b,8) != MapId(map)) return {};
        Grid grid{};
        grid.width=WeatherArt::Word(b,12); grid.height=WeatherArt::Word(b,16);
        grid.originX=std::bit_cast<int>(WeatherArt::Word(b,20));
        grid.originY=std::bit_cast<int>(WeatherArt::Word(b,24)); grid.step=WeatherArt::Word(b,28);
        if (!grid.width || !grid.height || grid.width>MaxSide || grid.height>MaxSide || !grid.step || grid.step>128 ||
            grid.originX < -1000000 || grid.originY < -1000000 || grid.originX>1000000 || grid.originY>1000000 ||
            b.size()!=Header+2ull*grid.width*grid.height) return {};
        // Exact internal name in addition to the path and ID. Validate the payload
        // before the texture is created so malformed bytes cannot hide the map.
        for (size_t i=0;i<64;++i)
            if (b[32+i]!=(i<map.size()?static_cast<unsigned char>(map[i]):0)) return {};
        std::uint32_t hash=2166136261u;
        for (size_t i=Header;i<b.size();i+=2)
        {
            hash=(hash^b[i])*16777619u; hash=(hash^b[i+1])*16777619u;
            const auto value=std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(b[i]|(std::uint16_t(b[i+1])<<8u)));
            if (value!=Unknown && (value< -16384 || value>16384)) return {};
        }
        if (hash!=WeatherArt::Word(b,96)) return {};
        D3D11_TEXTURE2D_DESC desc{}; desc.Width=grid.width; desc.Height=grid.height;
        desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1; desc.Format=DXGI_FORMAT_R16_SINT;
        desc.Usage=D3D11_USAGE_IMMUTABLE; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{b.data()+Header,grid.width*2,0};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc,&data,texture.GetAddressOf())) ||
            FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,grid.texture.GetAddressOf()))) return {};
        return grid;
    }
    inline WeatherArt::LoadState Load(const std::filesystem::path& root,std::string_view map,ID3D11Device* device,Grid& out)
    {
        out={};
        if (!WeatherArt::ValidMap(map)) return WeatherArt::LoadState::Missing;
        const auto path=root/std::string(map)/"roof.grid";
        std::error_code ec;
        const auto n=std::filesystem::file_size(path,ec);
        if(ec) return WeatherArt::LoadState::Missing;
        if(n<Header || n>Header+2ull*MaxSide*MaxSide) return WeatherArt::LoadState::Invalid;
        std::ifstream file(path,std::ios::binary);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(n));
        if(!file.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(n)) || file.peek()!=std::char_traits<char>::eof())
            return WeatherArt::LoadState::Invalid;
        out=FromBytes(map,device,bytes);
        return out.texture ? WeatherArt::LoadState::Loaded : WeatherArt::LoadState::Invalid;
    }
}
