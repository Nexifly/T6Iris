#include "StdInclude.hpp"
#include "Components/ExternalPropRenderer.hpp"
#include "Nexifly/Components/ImportedPropSolo.hpp"
#include <set>
#include "Components/ExternalMesh.hpp"
#include "Components/ExternalClipPose.hpp"
#include "Components/ExternalPropShaders.hpp"
#include "Nexifly/Components/ImportedNormalDds.hpp"

#include <d3d11_1.h>
#include <d3dcompiler.h>
#ifdef _MSC_VER
// The same stop as D3D11.cpp's (see the note there): the DirectX SDK (June 2010) has an older dcommon.h, found
// first, without D2D1_PIXEL_FORMAT and with the same include guard as the Windows SDK's, so wincodec.h stops at
// "wincodec.h(1173): 'PixelFormat': unknown override specifier". The type is declared here with the members the
// Windows SDK gives it. Nothing else of this file uses it.
struct D2D1_PIXEL_FORMAT
{
    DXGI_FORMAT format;
    UINT alphaMode;  // (a D2D1_ALPHA_MODE there)
};
#endif
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <utility>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace IWXMVM::Components::ExternalPropRenderer
{
    using Microsoft::WRL::ComPtr;
    namespace
    {
        struct Asset
        {
            std::uint64_t version{};
            std::shared_ptr<const ExternalMesh::Mesh> mesh;
            std::string status;
            std::vector<std::string> materialNames;
            std::optional<PropFloor::Box> bounds;
            std::set<std::string, std::less<>> authoredNormals;
        };
        std::optional<PropFloor::Box> BoundsOf(const std::shared_ptr<const ExternalMesh::Mesh>& mesh)
        {
            if (!mesh) return {};
            PropFloor::BoundsBuilder bounds;
            for (const auto& surface : mesh->surfaces)
                for (const auto& vertex : surface.vertices) bounds.Add(vertex.position);
            return bounds.Get();
        }
        std::mutex sceneMutex;
        std::map<std::filesystem::path, Asset> assets;
        std::shared_ptr<const std::vector<Instance>> placements;
        std::atomic<bool> haveInstances{};
        std::uint64_t revision = 0;
        std::atomic<std::uint64_t> sceneEpoch{};

        struct Surface
        {
            ComPtr<ID3D11Buffer> buffer;
            ComPtr<ID3D11Buffer> animated;
            std::size_t sourceIndex{};
            UINT count{};
            std::size_t material{};
            glm::vec3 center{};
        };
        // Values correspond to normalOptions.y in the prop's native shader.
        enum class NormalEncoding { Rgb, Bc5Unorm, Bc5Snorm };
        struct SampledTexture
        {
            ComPtr<ID3D11ShaderResourceView> view;
            NormalEncoding encoding = NormalEncoding::Rgb;
        };
        struct Material
        {
            std::string name;
            glm::vec4 tint;
            ComPtr<ID3D11ShaderResourceView> texture;
            SampledTexture authoredNormal;
        };
        struct Resident
        {
            std::uint64_t version{}, lastUsed{};
            std::shared_ptr<const ExternalMesh::Mesh> sourceMesh;
            std::optional<ExternalMesh::Skin::Rig> rig;
            std::vector<Surface> surfaces;
            std::vector<Material> materials;
        };
        struct Depth
        {
            UINT width{}, height{};
            DXGI_SAMPLE_DESC samples{};
            ComPtr<ID3D11DepthStencilView> target;
            ComPtr<ID3D11ShaderResourceView> view;
            ComPtr<ID3D11RenderTargetView> resolvedTarget;
            ComPtr<ID3D11ShaderResourceView> resolvedView;
        };
        struct Pipeline
        {
            ComPtr<ID3D11DeviceContext> draw;
            ComPtr<ID3D11DeviceContext1> immediate1;
            ComPtr<ID3DDeviceContextState> privateState;
            ComPtr<ID3D11VertexShader> seedVS, meshVS;
            ComPtr<ID3D11PixelShader> seedPS, seedMS, resolveMS, meshPS, transparentMeshPS;
            ComPtr<ID3D11InputLayout> layout;
            ComPtr<ID3D11Buffer> constants;
            ComPtr<ID3D11DepthStencilState> always, forward, reversed;
            ComPtr<ID3D11DepthStencilState> transparentForward, transparentReversed;
            ComPtr<ID3D11BlendState> alphaBlend;
            ComPtr<ID3D11RasterizerState> raster;
            ComPtr<ID3D11SamplerState> sampler;
            ComPtr<ID3D11ShaderResourceView> white;
        };
        std::map<std::filesystem::path, Resident> resident;
        struct Replacement
        {
            SampledTexture texture;
            std::uint64_t lastUsed{}, bytes{}, retryFrame{};
        };
        // Render-thread-owned: bound texture storage and cold I/O during a frame.
        constexpr std::uint64_t ReplacementBudget = 96ull << 20;
        constexpr std::size_t MaxReplacementEntries = 256;
        constexpr std::uint64_t ReplacementIdleFrames = 120;
        constexpr unsigned MaxColdReplacementsPerFrame = 2;
        // A DDS selected as a color cannot reuse its normal-channel binding, or vice versa.
        using ReplacementKey = std::pair<std::filesystem::path, bool>;
        std::map<ReplacementKey, Replacement> replacementTextures;
        std::uint64_t replacementBytes{};
        unsigned coldReplacementAttempts{};
        Pipeline pipeline;
        Depth depth;
        std::uint64_t residentEpoch{}, frame{};
        std::string pipelineFailure;
        std::string drawStatus;
        struct Constants
        {
            glm::vec4 modelX{}, modelY{}, modelZ{}, modelOrigin{};
            glm::vec4 eye{}, forward{}, left{}, up{}, tint{}, depth{}, normalOptions{}, uvMapping{1,1,0,0};
        };
        static_assert(sizeof(Constants) == 12 * 16);

        void Check(HRESULT result, const char* action)
        {
            if (FAILED(result))
                throw std::runtime_error(std::string(action) + " (HRESULT " +
                                         std::to_string(static_cast<unsigned long>(result)) + ")");
        }
        ComPtr<ID3DBlob> Compile(const char* entry, const char* profile)
        {
            ComPtr<ID3DBlob> code, error;
            const auto hr = D3DCompile(Shaders::Source, sizeof(Shaders::Source) - 1, "ExternalPropShaders", nullptr,
                                       nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &error);
            if (FAILED(hr) && error)
                throw std::runtime_error(static_cast<const char*>(error->GetBufferPointer()));
            Check(hr, "Compiling prop shader");
            return code;
        }
        ComPtr<ID3D11ShaderResourceView> Texture(ID3D11Device* device, UINT w, UINT h, const void* rgba)
        {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = w;
            desc.Height = h;
            desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{rgba, w * 4, 0};
            ComPtr<ID3D11Texture2D> image;
            Check(device->CreateTexture2D(&desc, &data, &image), "Uploading prop texture");
            ComPtr<ID3D11ShaderResourceView> srv;
            Check(device->CreateShaderResourceView(image.Get(), nullptr, &srv), "Creating prop texture view");
            return srv;
        }
        struct TextureBudgetExceeded : std::runtime_error
        {
            TextureBudgetExceeded()
                : std::runtime_error("Model normal-map preview budget exhausted; choose a smaller local texture") {}
        };

        ComPtr<ID3D11ShaderResourceView> LoadTexture(ID3D11Device* device, const std::filesystem::path& path,
                                                      std::uint64_t* remainingBytes = nullptr)
        {
            struct Apartment
            {
                HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); }
            } com;
            if (com.hr != RPC_E_CHANGED_MODE)
                Check(com.hr, "Initializing image decoder");
            ComPtr<IWICImagingFactory> wic;
            Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)),
                  "Creating image decoder");
            ComPtr<IWICBitmapDecoder> decoder;
            Check(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                 &decoder), "Opening texture");
            ComPtr<IWICBitmapFrameDecode> bitmap;
            Check(decoder->GetFrame(0, &bitmap), "Reading texture");
            UINT w = 0, h = 0;
            Check(bitmap->GetSize(&w, &h), "Reading texture size");
            // T6 is 32-bit; never allocate an unbounded decoded image in its address space.
            if (w == 0 || h == 0 || w > 16384 || h > 16384 || std::uint64_t(w) * h > 16777216)
                throw std::runtime_error("Texture exceeds the 16-megapixel import limit");
            const std::uint64_t decodedBytes = std::uint64_t(w) * h * 4;
            if (remainingBytes && decodedBytes > *remainingBytes)
                throw TextureBudgetExceeded{};
            ComPtr<IWICFormatConverter> converter;
            Check(wic->CreateFormatConverter(&converter), "Creating texture converter");
            Check(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr,
                                        0, WICBitmapPaletteTypeCustom), "Decoding texture");
            std::vector<BYTE> pixels(static_cast<std::size_t>(w) * h * 4);
            Check(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()),
                  "Reading texture pixels");
            auto result = Texture(device, w, h, pixels.data());
            if (remainingBytes) *remainingBytes -= decodedBytes;
            return result;
        }

        SampledTexture LoadNormalTexture(ID3D11Device* device, const std::filesystem::path& file,
                                         std::uint64_t* remainingBytes, bool authored = false)
        {
            if (!ImportedNormalDds::HasExtension(file))
                return {LoadTexture(device, file, remainingBytes)};
            std::ifstream input(file, std::ios::binary);
            const auto layout = ImportedNormalDds::ReadLayout(input);
            if (!layout)
            {
                // Older MTL-authored RGB normals could be decoded by WIC. Keep that behavior,
                // without offering ambiguous DXT packing as a new per-copy Normal map override.
                if (authored) return {LoadTexture(device, file, remainingBytes)};
                throw std::runtime_error("Unsupported or incomplete BC5 normal DDS");
            }
            if (remainingBytes && layout->topBytes > *remainingBytes) throw TextureBudgetExceeded{};
            std::vector<std::uint8_t> bytes(layout->topBytes);
            input.seekg(layout->offset);
            if (!input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
                throw std::runtime_error("Reading normal DDS pixels");
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = layout->width;
            desc.Height = layout->height;
            desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
            desc.Format = layout->format;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const D3D11_SUBRESOURCE_DATA data{bytes.data(), layout->rowBytes, layout->topBytes};
            ComPtr<ID3D11Texture2D> image;
            Check(device->CreateTexture2D(&desc, &data, &image), "Uploading BC5 normal DDS");
            SampledTexture result;
            Check(device->CreateShaderResourceView(image.Get(), nullptr, &result.view), "Creating BC5 normal view");
            result.encoding = layout->format == DXGI_FORMAT_BC5_SNORM ? NormalEncoding::Bc5Snorm : NormalEncoding::Bc5Unorm;
            if (remainingBytes) *remainingBytes -= layout->topBytes;
            return result;
        }

        void ClearReplacementTextures()
        {
            replacementTextures.clear();
            replacementBytes = 0;
            coldReplacementAttempts = 0;
        }

        const SampledTexture* ReplacementTexture(ID3D11Device* device, const std::filesystem::path& file, bool normal = false)
        {
            if (file.empty()) return nullptr;
            const bool dds = ImportedNormalDds::HasExtension(file);
            const ReplacementKey key{file, normal && dds};
            auto found = replacementTextures.find(key);
            if (found != replacementTextures.end())
            {
                auto& entry = found->second;
                entry.lastUsed = frame;
                if (entry.texture.view || frame < entry.retryFrame)
                    return entry.texture.view ? &entry.texture : nullptr;
            }
            if (coldReplacementAttempts >= MaxColdReplacementsPerFrame || ReplacementBudget - replacementBytes < 4 ||
                (found == replacementTextures.end() && replacementTextures.size() >= MaxReplacementEntries))
                return nullptr;

            if (found == replacementTextures.end()) found = replacementTextures.try_emplace(key).first;
            ++coldReplacementAttempts;
            auto& entry = found->second;
            entry.lastUsed = frame;
            const auto available = ReplacementBudget - replacementBytes;
            auto remaining = available;
            try
            {
                if (dds && !normal && ImportedNormalDds::IsSupported(file))
                    throw std::runtime_error("BC5 DDS belongs in the Normal map channel");
                entry.texture = normal ? LoadNormalTexture(device, file, &remaining)
                                       : SampledTexture{LoadTexture(device, file, &remaining)};
                entry.bytes = available - remaining;
                replacementBytes += entry.bytes;
                entry.retryFrame = 0;
            }
            catch (const TextureBudgetExceeded&)
            {
                // Keep the authored material. After a quiet interval, recalculate the budget.
                entry.retryFrame = frame + ReplacementIdleFrames;
            }
            catch (const std::exception& e)
            {
                entry.retryFrame = frame + ReplacementIdleFrames;
                LOG_WARN("Prop texture: {}", e.what());
            }
            return entry.texture.view ? &entry.texture : nullptr;
        }

        Pipeline MakePipeline(ID3D11Device* device)
        {
            Pipeline p;
            if (FAILED(device->CreateDeferredContext(0, &p.draw)))
            {
                // Single-threaded game devices reject deferred contexts. On D3D11.1 the
                // immediate context can instead swap its complete state as one operation.
                ComPtr<ID3D11Device1> device1;
                Check(device->QueryInterface(IID_PPV_ARGS(&device1)), "Prop rendering requires deferred contexts or D3D11.1");
                device->GetImmediateContext(&p.draw);
                Check(p.draw.As(&p.immediate1), "Opening game graphics context");
                const auto level = device->GetFeatureLevel();
                const UINT flags = (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED)
                                       ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
                Check(device1->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device),
                                                        nullptr, &p.privateState), "Creating isolated prop graphics state");
            }
            const auto seed = Compile("SeedVS", "vs_4_0");
            const auto mesh = Compile("MeshVS", "vs_4_0");
            Check(device->CreateVertexShader(seed->GetBufferPointer(), seed->GetBufferSize(), nullptr, &p.seedVS),
                  "Creating prop depth shader");
            Check(device->CreateVertexShader(mesh->GetBufferPointer(), mesh->GetBufferSize(), nullptr, &p.meshVS),
                  "Creating prop geometry shader");
            const auto pixel = [&](const char* entry, const char* profile, ID3D11PixelShader** shader)
            {
                const auto code = Compile(entry, profile);
                Check(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader),
                      "Creating prop pixel shader");
            };
            pixel("SeedPS", "ps_4_0", p.seedPS.GetAddressOf());
            pixel("MeshPS", "ps_4_0", p.meshPS.GetAddressOf());
            pixel("TransparentMeshPS", "ps_4_0", p.transparentMeshPS.GetAddressOf());
            if (device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_10_1)
            {
                pixel("SeedMS", "ps_4_1", p.seedMS.GetAddressOf());
                pixel("ResolveMS", "ps_4_1", p.resolveMS.GetAddressOf());
            }
            using Vertex = ExternalMesh::Vertex;
            const D3D11_INPUT_ELEMENT_DESC fields[] = {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0}};
            Check(device->CreateInputLayout(fields, 3, mesh->GetBufferPointer(), mesh->GetBufferSize(), &p.layout),
                  "Creating prop vertex layout");
            D3D11_BUFFER_DESC cb{};
            cb.ByteWidth = sizeof(Constants);
            cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            cb.Usage = D3D11_USAGE_DYNAMIC;
            cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            Check(device->CreateBuffer(&cb, nullptr, &p.constants), "Creating prop constants");
            const auto comparison = [&](D3D11_COMPARISON_FUNC func, D3D11_DEPTH_WRITE_MASK write,
                                        ID3D11DepthStencilState** out)
            {
                D3D11_DEPTH_STENCIL_DESC ds{};
                ds.DepthEnable = TRUE;
                ds.DepthWriteMask = write;
                ds.DepthFunc = func;
                Check(device->CreateDepthStencilState(&ds, out), "Creating prop depth state");
            };
            comparison(D3D11_COMPARISON_ALWAYS, D3D11_DEPTH_WRITE_MASK_ALL, p.always.GetAddressOf());
            comparison(D3D11_COMPARISON_LESS_EQUAL, D3D11_DEPTH_WRITE_MASK_ALL, p.forward.GetAddressOf());
            comparison(D3D11_COMPARISON_GREATER_EQUAL, D3D11_DEPTH_WRITE_MASK_ALL, p.reversed.GetAddressOf());
            comparison(D3D11_COMPARISON_LESS_EQUAL, D3D11_DEPTH_WRITE_MASK_ZERO, p.transparentForward.GetAddressOf());
            comparison(D3D11_COMPARISON_GREATER_EQUAL, D3D11_DEPTH_WRITE_MASK_ZERO, p.transparentReversed.GetAddressOf());
            D3D11_BLEND_DESC blend{};
            auto& targetBlend = blend.RenderTarget[0];
            targetBlend.BlendEnable = TRUE;
            targetBlend.SrcBlend = D3D11_BLEND_SRC_ALPHA;
            targetBlend.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            targetBlend.BlendOp = D3D11_BLEND_OP_ADD;
            targetBlend.SrcBlendAlpha = D3D11_BLEND_ONE;
            targetBlend.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            targetBlend.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            targetBlend.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            Check(device->CreateBlendState(&blend, &p.alphaBlend), "Creating transparent prop blend state");
            D3D11_RASTERIZER_DESC raster{};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = raster.MultisampleEnable = TRUE;
            Check(device->CreateRasterizerState(&raster, &p.raster), "Creating prop raster state");
            D3D11_SAMPLER_DESC sampler{};
            sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
            sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
            sampler.MaxLOD = D3D11_FLOAT32_MAX;
            Check(device->CreateSamplerState(&sampler, &p.sampler), "Creating prop sampler");
            const std::uint32_t white = 0xffffffffu;
            p.white = Texture(device, 1, 1, &white);
            return p;
        }

        Depth MakeDepth(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& frameDesc)
        {
            Depth result;
            result.width = frameDesc.Width;
            result.height = frameDesc.Height;
            result.samples = frameDesc.SampleDesc;
            const bool multisample = result.samples.Count > 1;
            D3D11_TEXTURE2D_DESC d{};
            d.Width = result.width;
            d.Height = result.height;
            d.MipLevels = d.ArraySize = 1;
            d.SampleDesc = result.samples;
            d.Format = DXGI_FORMAT_R32_TYPELESS;
            d.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> tex;
            Check(device->CreateTexture2D(&d, nullptr, &tex), "Creating prop depth buffer");
            D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
            dsv.Format = DXGI_FORMAT_D32_FLOAT;
            dsv.ViewDimension = multisample ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
            Check(device->CreateDepthStencilView(tex.Get(), &dsv, &result.target), "Creating prop depth target");
            D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = DXGI_FORMAT_R32_FLOAT;
            srv.ViewDimension = multisample ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
            if (!multisample) srv.Texture2D.MipLevels = 1;
            Check(device->CreateShaderResourceView(tex.Get(), &srv, &result.view), "Creating prop depth view");
            if (multisample)
            {
                d.SampleDesc = {1, 0};
                d.Format = DXGI_FORMAT_R32_FLOAT;
                d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                ComPtr<ID3D11Texture2D> single;
                Check(device->CreateTexture2D(&d, nullptr, &single), "Creating resolved prop depth");
                Check(device->CreateRenderTargetView(single.Get(), nullptr, &result.resolvedTarget), "Creating depth resolve target");
                Check(device->CreateShaderResourceView(single.Get(), nullptr, &result.resolvedView), "Creating resolved depth view");
            }
            return result;
        }

        Resident Upload(ID3D11Device* device, const ExternalMesh::Mesh& mesh, std::string& status)
        {
            Resident gpu;
            std::map<std::filesystem::path, ComPtr<ID3D11ShaderResourceView>> textures;
            for (const auto& source : mesh.materials)
            {
                auto texture = pipeline.white;
                if (!source.diffuseTexture.empty())
                {
                    auto [it, inserted] = textures.try_emplace(source.diffuseTexture, pipeline.white);
                    if (inserted)
                    {
                        try { it->second = LoadTexture(device, source.diffuseTexture); }
                        catch (const std::exception& e)
                        {
                            if (!status.empty()) status += "\n";
                            const auto name = source.diffuseTexture.filename().u8string();
                            status += std::string(name.begin(), name.end()) + ": " + e.what() + ". Using material color.";
                        }
                    }
                    texture = it->second;
                }
                gpu.materials.push_back({source.name, glm::vec4(source.diffuse, source.opacity), std::move(texture)});
            }
            // Only visible material slots can add an authored normal, and duplicate slots share the upload.
            // Protect the Win32 host without modifying source textures or downgrading the diffuse channel.
            std::uint64_t normalBytes = 64ull << 20;
            std::map<std::filesystem::path, SampledTexture> normalImages;
            for (const auto& surface : mesh.surfaces)
            {
                if (surface.vertices.empty()) continue;
                if (surface.material >= gpu.materials.size() ||
                    surface.vertices.size() > (std::numeric_limits<UINT>::max)() / sizeof(ExternalMesh::Vertex))
                    throw std::runtime_error("Invalid prop surface range");
                const auto& normalPath = mesh.materials[surface.material].normalTexture;
                if (!normalPath.empty())
                {
                    auto [entry, added] = normalImages.try_emplace(normalPath);
                    if (added)
                    {
                        try { entry->second = LoadNormalTexture(device, normalPath, &normalBytes, true); }
                        catch (const std::exception& e)
                        {
                            if (!status.empty()) status += "\n";
                            const auto name = normalPath.filename().u8string();
                            status += std::string(name.begin(),name.end()) + ": " + e.what() + ". Using geometry normals.";
                        }
                    }
                    gpu.materials[surface.material].authoredNormal = entry->second;
                }
                D3D11_BUFFER_DESC b{};
                b.ByteWidth = static_cast<UINT>(surface.vertices.size() * sizeof(ExternalMesh::Vertex));
                b.Usage = D3D11_USAGE_IMMUTABLE;
                b.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA init{surface.vertices.data(), 0, 0};
                Surface item;
                item.sourceIndex = static_cast<std::size_t>(&surface - mesh.surfaces.data());
                item.material = surface.material;
                item.count = static_cast<UINT>(surface.vertices.size());
                auto low = surface.vertices.front().position;
                auto high = low;
                for (const auto& vertex : surface.vertices)
                {
                    low = (glm::min)(low, vertex.position);
                    high = (glm::max)(high, vertex.position);
                }
                item.center = (low + high) * 0.5f;
                Check(device->CreateBuffer(&b, &init, &item.buffer), "Uploading prop geometry");
                if (!surface.weights.empty())
                {
                    b.Usage = D3D11_USAGE_DYNAMIC;
                    b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                    Check(device->CreateBuffer(&b, nullptr, &item.animated), "Creating animated prop vertex buffer");
                }
                gpu.surfaces.push_back(std::move(item));
            }
            return gpu;
        }
        Resident& GetAsset(ID3D11Device* device, const std::filesystem::path& source)
        {
            auto it = resident.find(source);
            Asset requested;
            {
                std::lock_guard lock(sceneMutex);
                auto& current = assets[source];
                if (it != resident.end() && it->second.version == current.version)
                {
                    it->second.lastUsed = frame;
                    return it->second;
                }
                requested.version = current.version;
                requested.mesh = current.mesh;
                requested.bounds = current.bounds;
            }
            Resident loaded;
            std::string status;
            try
            {
                if (!requested.mesh)
                    requested.mesh = std::make_shared<ExternalMesh::Mesh>(ExternalMesh::Load(source));
                if (!requested.bounds) requested.bounds = BoundsOf(requested.mesh);
                if (!requested.mesh->warnings.empty()) status = requested.mesh->warnings.front();
                loaded = Upload(device, *requested.mesh, status);
                if (!requested.mesh->bones.empty())
                {
                    loaded.rig = ExternalMesh::Skin::Prepare(requested.mesh->bones);
                    loaded.sourceMesh = requested.mesh;
                    if (status.empty()) status = std::to_string(requested.mesh->bones.size()) + " bones loaded";
                }
            }
            catch (const std::exception& e) { status = e.what(); }
            loaded.version = requested.version;
            loaded.lastUsed = frame;
            {
                std::lock_guard lock(sceneMutex);
                auto found = assets.find(source);
                if (found != assets.end() && found->second.version == requested.version)
                {
                    found->second.status = std::move(status);
                    found->second.materialNames.clear();
                    found->second.authoredNormals.clear();
                    for (const auto& material : loaded.materials)
                    {
                        found->second.materialNames.push_back(material.name);
                        if (material.authoredNormal.view)
                            found->second.authoredNormals.insert(material.name);
                    }
                    found->second.bounds = requested.bounds;
                    found->second.mesh.reset(); // geometry is resident on the GPU; reload from disk on device reset
                }
            }
            return resident.insert_or_assign(source, std::move(loaded)).first->second;
        }
        void UpdateConstants(const Constants& value)
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Check(pipeline.draw->Map(pipeline.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped),
                  "Updating prop transform");
            std::memcpy(mapped.pData, &value, sizeof(value));
            pipeline.draw->Unmap(pipeline.constants.Get(), 0);
        }
        void Report(std::string message)
        {
            std::lock_guard lock(sceneMutex);
            drawStatus = std::move(message);
        }
    }

    void Publish(std::vector<Instance> instances)
    {
        const bool active = !instances.empty();
        if (!active && !haveInstances.load()) return;
        auto next = active ? std::make_shared<const std::vector<Instance>>(std::move(instances)) : nullptr;
        std::lock_guard lock(sceneMutex);
        placements = std::move(next);
        haveInstances.store(active);
    }
    bool HasInstances() { return haveInstances.load(); }

    void ResetScene()
    {
        std::lock_guard lock(sceneMutex);
        placements.reset();
        haveInstances.store(false);
        assets.clear();
        drawStatus.clear();
        ++sceneEpoch;
    }

    void SetAsset(const std::filesystem::path& path, std::shared_ptr<const ExternalMesh::Mesh> mesh)
    {
        const auto bounds = BoundsOf(mesh);  // scan once, outside the scene lock
        std::lock_guard lock(sceneMutex);
        assets[path.lexically_normal()] = {++revision, std::move(mesh), {}, {}, bounds};
    }

    std::optional<PropFloor::Box> LocalBounds(const std::filesystem::path& path)
    {
        std::lock_guard lock(sceneMutex);
        const auto it = assets.find(path.lexically_normal());
        return it == assets.end() ? std::nullopt : it->second.bounds;
    }

    std::vector<std::string> MaterialNames(const std::filesystem::path& path)
    {
        std::lock_guard lock(sceneMutex);
        const auto it = assets.find(path.lexically_normal());
        return it == assets.end() ? std::vector<std::string>{} : it->second.materialNames;
    }

    bool HasAuthoredNormal(const std::filesystem::path& source, std::string_view material)
    {
        std::lock_guard lock(sceneMutex);
        const auto it = assets.find(source.lexically_normal());
        return it != assets.end() && it->second.authoredNormals.contains(material);
    }

    std::string Status(const std::filesystem::path& path)
    {
        std::lock_guard lock(sceneMutex);
        if (!drawStatus.empty()) return drawStatus;
        const auto it = assets.find(path.lexically_normal());
        return it == assets.end() ? std::string{} : it->second.status;
    }

    void NewFrame()
    {
        ++frame;
        coldReplacementAttempts = 0;
        if (const auto epoch = sceneEpoch.load(); residentEpoch != epoch)
        {
            resident.clear();
            ClearReplacementTextures();
            depth = {};
            residentEpoch = epoch;
        }
        if (frame % 60 != 0) return;
        std::erase_if(replacementTextures, [](const auto& item) {
            if (frame - item.second.lastUsed <= ReplacementIdleFrames) return false;
            replacementBytes -= item.second.bytes;
            return true;
        });
        if (resident.empty()) return;
        std::erase_if(resident, [](const auto& item) { return frame - item.second.lastUsed > 300; });
        if (resident.empty() && !HasInstances()) depth = {};
    }

    void ReleaseDevice()
    {
        resident.clear();
        ClearReplacementTextures();
        depth = {};
        pipeline = {};
        pipelineFailure.clear();
    }

    ID3D11ShaderResourceView* Draw(ID3D11Device* device, ID3D11DeviceContext* immediate,
                                  ID3D11RenderTargetView* target, ID3D11ShaderResourceView* worldDepth, const View& view,
                                  std::uint64_t previewSoloTrack)
    {
        std::shared_ptr<const std::vector<Instance>> draws;
        {
            std::lock_guard lock(sceneMutex);
            draws = placements;
        }
        if (!draws || !device || !immediate || !target) return nullptr;
        if (!worldDepth)
        {
            Report("Waiting for the game's scene depth.");
            return nullptr;
        }
        if (!(view.zNear > 0 && view.tanHalfFovX > 0 && view.tanHalfFovY > 0)) return nullptr;
        if (!pipelineFailure.empty()) { Report(pipelineFailure); return nullptr; }
        try
        {
            ComPtr<ID3D11Device> sourceDevice;
            worldDepth->GetDevice(&sourceDevice);
            D3D11_SHADER_RESOURCE_VIEW_DESC sourceDesc{};
            worldDepth->GetDesc(&sourceDesc);
            const bool sourceMS = sourceDesc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DMS;
            if (sourceDevice.Get() != device || (!sourceMS && sourceDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D))
                throw std::runtime_error("Scene depth is unavailable for this graphics mode");
            if (!pipeline.draw)
            {
                try { pipeline = MakePipeline(device); }
                catch (const std::exception& e) { pipelineFailure = e.what(); throw; }
            }
            ComPtr<ID3D11Resource> resource;
            target->GetResource(&resource);
            ComPtr<ID3D11Texture2D> frameTexture;
            Check(resource.As(&frameTexture), "Reading game frame dimensions");
            D3D11_TEXTURE2D_DESC size{};
            frameTexture->GetDesc(&size);
            if ((size.SampleDesc.Count > 1 || sourceMS) && !pipeline.resolveMS)
                throw std::runtime_error("Multisample prop rendering requires Direct3D feature level 10.1 or higher");
            if (size.Width != depth.width || size.Height != depth.height || size.SampleDesc.Count != depth.samples.Count ||
                size.SampleDesc.Quality != depth.samples.Quality)
                depth = MakeDepth(device, size);

            for (const auto& instance : *draws)
                GetAsset(device, instance.source);
            // Keep recently visible assets while scrubbing. Bound the number retained after
            // deletion and release idle resources, including after a seek across many clips.
            std::erase_if(resident, [](const auto& item)
            {
                const auto age = frame - item.second.lastUsed;
                return age > 300 || (age > 0 && resident.size() > 32);
            });
            const auto opacityOf = [](const Instance& instance, const auto& material) {
                float opacity = material.tint.a;
                if (const auto it = instance.materialOpacity.find(material.name);
                    it != instance.materialOpacity.end() && std::isfinite(it->second))
                    opacity *= std::clamp(it->second, 0.0f, 1.0f);
                return opacity;
            };
            const auto isolated = ImportedPropSolo::OnScreen(previewSoloTrack, *draws, [](const Instance& instance) { return instance.previewSoloTrack; },
                [&](const Instance& instance) {
                    const auto& mesh = resident.at(instance.source);
                    return std::ranges::any_of(mesh.surfaces, [&](const auto& surface) {
                        return opacityOf(instance, mesh.materials[surface.material]) > 0.0f;
                    });
                });
            const bool visibleMesh = std::ranges::any_of(*draws, [&](const Instance& instance) {
                return ImportedPropSolo::Draws(isolated, instance.previewSoloTrack) &&
                       !resident.at(instance.source).surfaces.empty();
            });
            Report({});
            if (!visibleMesh) return nullptr;

            struct StateScope
            {
                ComPtr<ID3DDeviceContextState> previous;
                StateScope()
                {
                    if (pipeline.immediate1)
                        pipeline.immediate1->SwapDeviceContextState(pipeline.privateState.Get(), &previous);
                }
                ~StateScope()
                {
                    if (previous)
                    {
                        pipeline.draw->ClearState(); // drop all references to this frame's back buffer
                        pipeline.immediate1->SwapDeviceContextState(previous.Get(), nullptr);
                    }
                }
            } state;
            auto* dc = pipeline.draw.Get();
            Constants c{};
            c.eye = glm::vec4(view.origin, 0);
            c.forward = glm::vec4(view.axes[0], 0);
            c.left = glm::vec4(view.axes[1], 1.0f / view.tanHalfFovX);
            c.up = glm::vec4(view.axes[2], 1.0f / view.tanHalfFovY);
            c.depth = {1.0f / static_cast<float>(size.Width), 1.0f / static_cast<float>(size.Height),
                       view.zNear, view.reversed ? 1.0f : 0.0f};
            UpdateConstants(c);
            D3D11_VIEWPORT vp{0, 0, static_cast<float>(size.Width), static_cast<float>(size.Height), 0, 1};
            dc->RSSetViewports(1, &vp);
            dc->RSSetState(pipeline.raster.Get());
            dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            dc->PSSetConstantBuffers(0, 1, pipeline.constants.GetAddressOf());
            dc->VSSetConstantBuffers(0, 1, pipeline.constants.GetAddressOf());
            dc->OMSetRenderTargets(0, nullptr, depth.target.Get());
            dc->OMSetDepthStencilState(pipeline.always.Get(), 0);
            dc->VSSetShader(pipeline.seedVS.Get(), nullptr, 0);
            dc->PSSetShader(sourceMS ? pipeline.seedMS.Get() : pipeline.seedPS.Get(), nullptr, 0);
            dc->PSSetShaderResources(sourceMS ? 1 : 0, 1, &worldDepth);
            dc->Draw(3, 0);

            dc->OMSetRenderTargets(1, &target, depth.target.Get());
            dc->OMSetDepthStencilState(view.reversed ? pipeline.reversed.Get() : pipeline.forward.Get(), 0);
            dc->IASetInputLayout(pipeline.layout.Get());
            dc->VSSetShader(pipeline.meshVS.Get(), nullptr, 0);
            dc->PSSetShader(pipeline.meshPS.Get(), nullptr, 0);
            dc->PSSetSamplers(0, 1, pipeline.sampler.GetAddressOf());
            const UINT stride = sizeof(ExternalMesh::Vertex), offset = 0;
            using Pose = std::optional<ExternalMesh::Skin::Palette>;
            struct TransparentSurface
            {
                std::size_t instanceIndex;
                const Surface* surface;
                float opacity;
                float distance;
            };
            std::vector<Pose> poses(draws->size());
            std::vector<TransparentSurface> transparent;
            const auto setTransform = [&](const Instance& instance)
            {
                c.modelX = glm::vec4(instance.axes[0] * instance.scale, 0);
                c.modelY = glm::vec4(instance.axes[1] * instance.scale, 0);
                c.modelZ = glm::vec4(instance.axes[2] * instance.scale, 0);
                c.modelOrigin = glm::vec4(instance.origin, 0);
            };
            const auto drawSurface = [&](const Instance& instance, const Resident& mesh, const Pose& pose,
                                         const Surface& surface, float opacity)
            {
                auto* buffer = surface.buffer.Get();
                if (pose && surface.animated)
                {
                    auto vertices = ExternalMesh::Skin::Deform(mesh.sourceMesh->surfaces[surface.sourceIndex], *pose);
                    D3D11_MAPPED_SUBRESOURCE mapped{};
                    Check(dc->Map(surface.animated.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "Updating animated model");
                    std::memcpy(mapped.pData, vertices.data(), vertices.size() * sizeof(ExternalMesh::Vertex));
                    dc->Unmap(surface.animated.Get(), 0);
                    buffer = surface.animated.Get();
                }
                const auto& material = mesh.materials[surface.material];
                const auto uv = instance.materialUv.find(material.name);
                const auto& map = uv != instance.materialUv.end() && Types::MaterialUv::Valid(uv->second)
                                  ? uv->second : Types::MaterialUv::identity;
                c.uvMapping = {map[0], map[1], map[2], map[3]};
                c.tint = glm::vec4(glm::vec3(material.tint), opacity);
                if (auto it = instance.materialTints.find(material.name); it != instance.materialTints.end())
                {
                    const auto& rgb = it->second;
                    c.tint *= glm::vec4(rgb[0], rgb[1], rgb[2], 1.0f);
                }
                auto* color = material.texture.Get();
                if (const auto replacement = instance.materialTextures.find(material.name);
                    replacement != instance.materialTextures.end())
                    if (const auto* image = ReplacementTexture(device, replacement->second))
                        color = image->view.Get();
                const auto* normal = &material.authoredNormal;
                c.normalOptions.x = normal->view ? 1.0f : 0.0f;
                if (const auto replacement = instance.materialNormals.find(material.name);
                    replacement != instance.materialNormals.end() && std::isfinite(replacement->second.second))
                {
                    const float strength = std::clamp(replacement->second.second, 0.0f, 2.0f);
                    if (strength == 0.f)
                        c.normalOptions.x = 0.f;
                    else if (replacement->second.first.empty())
                        c.normalOptions.x = normal->view ? strength : 0.f; // strength of the source texture, without relinking
                    else if (const auto* overrideImage = ReplacementTexture(device, replacement->second.first, true))
                    {
                        normal = overrideImage;
                        c.normalOptions.x = strength;
                    }
                    // Missing replacement: keep the imported normal, not a stale texture from another copy.
                }
                c.normalOptions.y = static_cast<float>(normal->encoding);
                UpdateConstants(c);
                ID3D11ShaderResourceView* textures[] = {color, normal->view.Get()};
                dc->PSSetShaderResources(2, 2, textures);
                dc->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
                dc->Draw(surface.count, 0);
            };
            for (std::size_t index = 0; index < draws->size(); ++index)
            {
                const auto& instance = (*draws)[index];
                if (!ImportedPropSolo::Draws(isolated, instance.previewSoloTrack)) continue;
                const auto& mesh = resident.at(instance.source);
                setTransform(instance);
                if (mesh.rig && (instance.basePose || instance.upperPose))
                    poses[index] = ExternalMesh::Skin::ClipPose(*mesh.sourceMesh, *mesh.rig, instance.basePose.get(),
                                                                instance.upperPose.get());
                for (const auto& surface : mesh.surfaces)
                {
                    const float opacity = opacityOf(instance, mesh.materials[surface.material]);
                    if (opacity >= 1.0f)
                    {
                        drawSurface(instance, mesh, poses[index], surface, opacity);
                    }
                    else if (opacity > 0.0f)
                    {
                        const auto center = instance.origin + instance.axes * (surface.center * instance.scale);
                        const float distance = glm::dot(center - view.origin, view.axes[0]);
                        transparent.push_back({index, &surface, opacity, std::isfinite(distance) ? distance : 0.0f});
                    }
                }
            }
            if (!transparent.empty())
            {
                std::ranges::stable_sort(transparent, std::greater{}, &TransparentSurface::distance);
                dc->OMSetBlendState(pipeline.alphaBlend.Get(), nullptr, UINT_MAX);
                dc->OMSetDepthStencilState(
                    view.reversed ? pipeline.transparentReversed.Get() : pipeline.transparentForward.Get(), 0);
                dc->PSSetShader(pipeline.transparentMeshPS.Get(), nullptr, 0);
                for (const auto& entry : transparent)
                {
                    const auto& instance = (*draws)[entry.instanceIndex];
                    setTransform(instance);
                    drawSurface(instance, resident.at(instance.source), poses[entry.instanceIndex], *entry.surface,
                                entry.opacity);
                }
                dc->OMSetBlendState(nullptr, nullptr, UINT_MAX);
            }
            if (depth.resolvedTarget)
            {
                dc->OMSetRenderTargets(1, depth.resolvedTarget.GetAddressOf(), nullptr);
                dc->IASetInputLayout(nullptr);
                dc->VSSetShader(pipeline.seedVS.Get(), nullptr, 0);
                dc->PSSetShader(pipeline.resolveMS.Get(), nullptr, 0);
                dc->PSSetShaderResources(1, 1, depth.view.GetAddressOf());
                dc->Draw(3, 0);
            }

            if (!pipeline.immediate1)
            {
                ComPtr<ID3D11CommandList> commands;
                Check(dc->FinishCommandList(FALSE, &commands), "Finishing prop draw");
                immediate->ExecuteCommandList(commands.Get(), TRUE);
            }
            return depth.resolvedView ? depth.resolvedView.Get() : depth.view.Get();
        }
        catch (const std::exception& e)
        {
            // Discard any incomplete command list and release its bindings to the swap chain.
            if (pipeline.draw && !pipeline.immediate1)
            {
                ComPtr<ID3D11CommandList> discard;
                pipeline.draw->FinishCommandList(FALSE, &discard);
            }
            Report(e.what());
            return nullptr;
        }
    }
}
