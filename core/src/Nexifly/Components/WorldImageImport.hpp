#pragma once
#include <d3d11.h>
#include <d3dx11.h>
#include <bcrypt.h>
#ifdef _MSC_VER
// Same DirectX SDK (June 2010) dcommon.h clash as D3D11.cpp: wincodec.h needs D2D1_PIXEL_FORMAT.
struct D2D1_PIXEL_FORMAT
{
    DXGI_FORMAT format;
    UINT alphaMode;
};
#endif
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace IWXMVM::Components::WorldImageImport
{
    enum class Channel { Color, Normal };
    enum class Kind { Unknown, Png, Jpeg };
    inline constexpr std::size_t MAX_FILE = 16u << 20;
    inline constexpr std::uint64_t MAX_CACHE_BYTES = 256ull << 20;
    inline constexpr std::size_t MAX_CACHE_FILES = 256;
    inline constexpr std::size_t MAX_SOURCE_PIXELS = 8u << 20;
    inline constexpr UINT MAX_SOURCE_SIDE = 4096;

    inline Kind Identify(std::span<const std::uint8_t> bytes)
    {
        constexpr std::array<std::uint8_t, 8> png{0x89, 'P', 'N', 'G', 13, 10, 26, 10};
        if (bytes.size() >= png.size() && std::equal(png.begin(), png.end(), bytes.begin())) return Kind::Png;
        if (bytes.size() >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff) return Kind::Jpeg;
        return Kind::Unknown;
    }

    struct Plan
    {
        UINT width, height, mips;
        DXGI_FORMAT format;
        Channel channel;
    };

    inline bool IsSrgb(DXGI_FORMAT format)
    {
        switch (format)
        {
            case DXGI_FORMAT_BC1_UNORM_SRGB: case DXGI_FORMAT_BC2_UNORM_SRGB:
            case DXGI_FORMAT_BC3_UNORM_SRGB: case DXGI_FORMAT_BC7_UNORM_SRGB:
            case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
                return true;
            default: return false;
        }
    }

    inline bool CanConvert(DXGI_FORMAT format, Channel channel)
    {
        if (channel == Channel::Normal)
            // Conventional tangent-space PNG/JPEG R/G. Do not infer an alpha swizzle or signed texture encoding.
            return format == DXGI_FORMAT_BC5_UNORM;
        switch (format)
        {
            case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB:
            case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
            case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
            case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB:
            case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
                return true;
            default: return false;
        }
    }

    inline std::optional<Plan> MakePlan(UINT width, UINT height, DXGI_FORMAT format, Channel channel)
    {
        if (!width || !height || width > MAX_SOURCE_SIDE || height > MAX_SOURCE_SIDE ||
            std::uint64_t(width) * height > MAX_SOURCE_PIXELS || !CanConvert(format, channel))
            return std::nullopt;
        const bool expensive = format == DXGI_FORMAT_BC7_UNORM || format == DXGI_FORMAT_BC7_UNORM_SRGB;
        const bool blocks = (format >= DXGI_FORMAT_BC1_UNORM && format <= DXGI_FORMAT_BC5_SNORM) || expensive;
        const auto longest = std::max(width, height);
        const auto limit = std::min(longest, expensive ? 512u : 1024u);
        const auto fit = [&](UINT value) {
            const auto scaled = std::max((value * limit + longest / 2) / longest, 1u);
            return blocks ? (scaled + 3u) & ~3u : scaled;
        };
        width = fit(width);
        height = fit(height);
        return Plan{width, height, static_cast<UINT>(std::bit_width(std::max(width, height))), format, channel};
    }

    struct Source
    {
        Kind kind{};
        UINT width{}, height{};
    };

    // Use the same legacy DirectX/WIC loader as Iris's existing local textures, but inspect before allocating.
    // These small SEH wrappers have no C++ objects that need unwinding.
    inline HRESULT ReadImageInfo(const std::uint8_t* bytes, std::size_t size, D3DX11_IMAGE_INFO* info)
    {
        __try { return D3DX11GetImageInfoFromMemory(bytes, size, nullptr, info, nullptr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return E_FAIL; }
    }

    inline HRESULT LoadTexture(ID3D11Device* device, const std::uint8_t* bytes, std::size_t size,
                               D3DX11_IMAGE_LOAD_INFO* info, ID3D11Resource** image)
    {
        __try { return D3DX11CreateTextureFromMemory(device, bytes, size, info, nullptr, image, nullptr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return E_FAIL; }
    }

    inline HRESULT SaveTexture(ID3D11DeviceContext* context, ID3D11Resource* image, ID3D10Blob** dds)
    {
        __try { return D3DX11SaveTextureToMemory(context, image, D3DX11_IFF_DDS, dds, 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return E_FAIL; }
    }

    inline std::optional<Source> Inspect(std::span<const std::uint8_t> bytes)
    {
        if (bytes.empty() || bytes.size() > MAX_FILE) return std::nullopt;
        const auto kind = Identify(bytes);
        if (kind == Kind::Unknown) return std::nullopt;
        D3DX11_IMAGE_INFO info{};
        if (FAILED(ReadImageInfo(bytes.data(), bytes.size(), &info)) || info.ArraySize != 1 || info.Depth != 1 ||
            info.ResourceDimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D ||
            (kind == Kind::Png ? info.ImageFileFormat != D3DX11_IFF_PNG : info.ImageFileFormat != D3DX11_IFF_JPG))
            return std::nullopt;
        return Source{kind, info.Width, info.Height};
    }

    inline HRESULT ReadRgba(std::span<const std::uint8_t> bytes, const Source& source, std::uint8_t* pixels)
    {
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        auto hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
        if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size()));
        if (SUCCEEDED(hr)) hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
        UINT width = 0, height = 0;
        if (SUCCEEDED(hr)) hr = frame->GetSize(&width, &height);
        if (FAILED(hr) || width != source.width || height != source.height) return E_FAIL;
        if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
        if (SUCCEEDED(hr))
            hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr,
                                       0.0, WICBitmapPaletteTypeCustom);
        return FAILED(hr) ? hr : converter->CopyPixels(nullptr, width * 4u, width * height * 4u, pixels);
    }

    inline HRESULT DecodeRgba(std::span<const std::uint8_t> bytes, const Source& source, std::uint8_t* pixels)
    {
        __try { return ReadRgba(bytes, source, pixels); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return E_FAIL; }
    }

    inline void Resample(const std::uint8_t* rgba, UINT width, UINT height, std::uint8_t* dest,
                          UINT toWidth, UINT toHeight, Channel channel)
    {
        if (width == toWidth && height == toHeight)
        {
            std::copy_n(rgba, std::size_t(width) * height * 4, dest);
            return;
        }
        static const auto fromSrgb = [] {
            std::array<double, 256> table{};
            for (std::size_t i = 0; i < table.size(); ++i)
            {
                const double value = static_cast<double>(i) / 255.0;
                table[i] = value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
            }
            return table;
        }();
        static const auto toSrgb = [] {
            std::array<std::uint8_t, 4097> table{};
            for (std::size_t i = 0; i < table.size(); ++i)
            {
                const double value = static_cast<double>(i) / 4096.0;
                const double encoded = value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
                table[i] = static_cast<std::uint8_t>(std::lround(encoded * 255.0));
            }
            return table;
        }();
        for (UINT y = 0; y < toHeight; ++y)
            for (UINT x = 0; x < toWidth; ++x)
            {
                const auto left = x * width, right = (x + 1) * width;
                const auto top = y * height, bottom = (y + 1) * height;
                std::array<double, 4> sum{};
                double total = 0;
                for (UINT sy = top / toHeight; sy < (bottom + toHeight - 1) / toHeight; ++sy)
                    for (UINT sx = left / toWidth; sx < (right + toWidth - 1) / toWidth; ++sx)
                    {
                        const auto horizontal = std::min(right, (sx + 1) * toWidth) - std::max(left, sx * toWidth);
                        const auto vertical = std::min(bottom, (sy + 1) * toHeight) - std::max(top, sy * toHeight);
                        const double weight = static_cast<double>(horizontal) * vertical;
                        const auto* pixel = rgba + (std::size_t(sy) * width + sx) * 4;
                        if (channel == Channel::Color)
                        {
                            // Filter straight-alpha inputs as premultiplied, linear-light color to avoid dark fringes.
                            for (std::size_t c = 0; c < 3; ++c) sum[c] += fromSrgb[pixel[c]] * pixel[3] * weight;
                            sum[3] += pixel[3] * weight;
                        }
                        else
                            for (std::size_t c = 0; c < 4; ++c) sum[c] += pixel[c] * weight;
                        total += weight;
                    }
                auto* out = dest + (std::size_t(y) * toWidth + x) * 4;
                if (channel == Channel::Color)
                {
                    for (std::size_t c = 0; c < 3; ++c)
                        out[c] = sum[3] > 0.0 ? toSrgb[std::lround(std::clamp(sum[c] / sum[3], 0.0, 1.0) * 4096)] : 0;
                    out[3] = static_cast<std::uint8_t>(std::lround(sum[3] / total));
                }
                else
                    for (std::size_t c = 0; c < 4; ++c) out[c] = static_cast<std::uint8_t>(std::lround(sum[c] / total));
            }
    }

    inline std::vector<std::uint8_t> PrepareMips(std::span<const std::uint8_t> bytes, const Source& source, const Plan& plan)
    {
        std::vector<std::uint8_t> rgba(std::size_t(source.width) * source.height * 4);
        if (FAILED(DecodeRgba(bytes, source, rgba.data()))) return {};
        // Uncompressed DDS with explicit complete mips; DirectX only converts/compresses the predetermined bytes.
        constexpr std::size_t header = 148;
        std::size_t size = header;
        auto w = plan.width, h = plan.height;
        for (UINT level = 0; level < plan.mips; ++level)
        {
            size += std::size_t(w) * h * 4;
            w = std::max(w / 2, 1u);
            h = std::max(h / 2, 1u);
        }
        std::vector<std::uint8_t> dds(size);
        const auto set = [&](std::size_t offset, std::uint32_t value) {
            for (unsigned shift = 0; shift < 32; shift += 8)
                dds[offset++] = static_cast<std::uint8_t>((value >> shift) & 0xff);
        };
        set(0, 0x20534444u); // DDS magic, header, DX10 fourCC and view format
        set(4, 124);
        set(8, plan.mips > 1 ? 0x2100fu : 0x100fu);
        set(12, plan.height);
        set(16, plan.width);
        set(20, plan.width * 4u);
        set(28, plan.mips);
        set(76, 32);
        set(80, 4);
        set(84, 0x30315844u);
        set(108, plan.mips > 1 ? 0x401008u : 0x1000u);
        // DirectX implicitly changes transfer when source and destination tags differ, even with FILTER_NONE.
        set(128, IsSrgb(plan.format) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM);
        set(132, D3D11_RESOURCE_DIMENSION_TEXTURE2D);
        set(140, 1); // one item, not a cubemap or texture array
        w = plan.width;
        h = plan.height;
        std::size_t pos = header;
        Resample(rgba.data(), source.width, source.height, dds.data() + pos, w, h, plan.channel);
        for (UINT level = 1; level < plan.mips; ++level)
        {
            const auto next = pos + std::size_t(w) * h * 4;
            const auto nextW = std::max(w / 2, 1u), nextH = std::max(h / 2, 1u);
            Resample(dds.data() + pos, w, h, dds.data() + next, nextW, nextH, plan.channel);
            pos = next;
            w = nextW;
            h = nextH;
        }
        return dds;
    }

    inline Microsoft::WRL::ComPtr<ID3D10Blob> Convert(ID3D11Device* device, std::span<const std::uint8_t> bytes,
                                                      const Plan& plan)
    {
        using Microsoft::WRL::ComPtr;
        if (!device) return {};
        const auto source = Inspect(bytes);
        if (!source) return {};
        const auto planned = MakePlan(source->width, source->height, plan.format, plan.channel);
        if (!planned || plan.width != planned->width || plan.height != planned->height || plan.mips != planned->mips)
            return {};
        const auto mipDds = PrepareMips(bytes, *source, plan);
        if (mipDds.empty()) return {};
        D3DX11_IMAGE_LOAD_INFO info;
        info.Width = plan.width;
        info.Height = plan.height;
        info.Depth = 1;
        info.FirstMipLevel = 0;
        info.MipLevels = plan.mips;
        info.Usage = D3D11_USAGE_DEFAULT;
        info.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        info.CpuAccessFlags = info.MiscFlags = 0;
        info.Format = plan.format;
        info.Filter = info.MipFilter = D3DX11_FILTER_NONE;
        ComPtr<ID3D11Resource> texture;
        if (FAILED(LoadTexture(device, mipDds.data(), mipDds.size(), &info, &texture)) || !texture)
            return {};
        ComPtr<ID3D11Texture2D> tex2D;
        if (FAILED(texture.As(&tex2D))) return {};
        D3D11_TEXTURE2D_DESC actual{};
        tex2D->GetDesc(&actual);
        if (actual.Width != plan.width || actual.Height != plan.height || actual.MipLevels != plan.mips ||
            actual.Format != plan.format || actual.ArraySize != 1)
            return {};
        ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(&context);
        ComPtr<ID3D10Blob> dds;
        if (!context || FAILED(SaveTexture(context.Get(), texture.Get(), &dds)) || !dds ||
            dds->GetBufferSize() < 128 || dds->GetBufferSize() > MAX_FILE)
            return {};
        return dds;
    }

    inline std::optional<std::wstring> CacheName(std::wstring_view filename, std::span<const std::uint8_t> bytes,
                                                 const Plan& plan)
    {
        struct Sha
        {
            BCRYPT_ALG_HANDLE provider{};
            BCRYPT_HASH_HANDLE handle{};
            ~Sha()
            {
                if (handle) BCryptDestroyHash(handle);
                if (provider) BCryptCloseAlgorithmProvider(provider, 0);
            }
        } sha;
        // Include the policy version, output profile and mode so different channels can't share an incompatible cache.
        std::array<std::uint32_t, 6> profile{2u, plan.width, plan.height, plan.mips, static_cast<UINT>(plan.format),
                                            static_cast<UINT>(plan.channel)};
        std::array<std::uint8_t, 32> digest{};
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&sha.provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) ||
            !BCRYPT_SUCCESS(BCryptCreateHash(sha.provider, &sha.handle, nullptr, 0, nullptr, 0, 0)) ||
            !BCRYPT_SUCCESS(BCryptHashData(sha.handle, reinterpret_cast<PUCHAR>(profile.data()), sizeof(profile), 0)) ||
            !BCRYPT_SUCCESS(BCryptHashData(sha.handle, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0)) ||
            !BCRYPT_SUCCESS(BCryptFinishHash(sha.handle, digest.data(), static_cast<ULONG>(digest.size()), 0)))
            return std::nullopt;
        std::wstring name;
        for (const auto letter : filename)
        {
            if (name.size() == 56) break;
            // The source basename came from Windows; reject control/special filename bytes even in fixtures.
            name += (letter >= 32 && std::wstring_view(L"<>:\"/\\|?*").find(letter) == std::wstring_view::npos)
                ? letter : L'_';
        }
        if (!name.empty() && name.back() >= 0xd800 && name.back() <= 0xdbff) name.pop_back();
        if (name.empty()) name = L"Imported image";
        name += L" -- wmi-";
        constexpr wchar_t hex[] = L"0123456789abcdef";
        for (std::size_t i = 0; i < 16; ++i)
        {
            name += hex[digest[i] >> 4];
            name += hex[digest[i] & 0xf];
        }
        return name + L".dds";
    }

    enum class CacheResult { Saved, AlreadyExists, Limit, Failed };

    inline CacheResult SaveCache(const std::filesystem::path& path, std::span<const std::uint8_t> bytes)
    {
        if (bytes.size() < 128 || bytes.size() > MAX_FILE || !path.is_absolute()) return CacheResult::Failed;
        std::error_code error;
        const auto parent = path.parent_path();
        std::filesystem::create_directories(parent, error);
        if (error) return CacheResult::Failed;
        if (std::filesystem::is_regular_file(path, error)) return CacheResult::AlreadyExists;
        error.clear();
        std::uint64_t existingBytes = 0;
        std::size_t existingFiles = 0;
        for (std::filesystem::directory_iterator entry(parent, error), end; !error && entry != end; entry.increment(error))
        {
            if (!entry->is_regular_file(error) || error) continue;
            const auto size = entry->file_size(error);
            if (error) break;
            if (++existingFiles >= MAX_CACHE_FILES || size > MAX_CACHE_BYTES - existingBytes) return CacheResult::Limit;
            existingBytes += size;
            if (bytes.size() > MAX_CACHE_BYTES - existingBytes) return CacheResult::Limit;
        }
        if (error) return CacheResult::Failed;
        auto temporary = path;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
        const auto file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return CacheResult::Failed;
        DWORD written = 0;
        const bool complete = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                              written == bytes.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (complete && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH))
            return CacheResult::Saved;
        std::filesystem::remove(temporary, error);
        if (complete && std::filesystem::is_regular_file(path, error))
            return CacheResult::AlreadyExists;
        return CacheResult::Failed;
    }
}
