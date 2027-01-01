#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <d3d11.h>
#include <nlohmann/json.hpp>
#include <wrl/client.h>

namespace IWXMVM::Components::StockSurfaceTextures
{
    // Use the visible mip's aspect, not the square dimensions of the swatch button.
    inline float TextureAspect(ID3D11ShaderResourceView* view)
    {
        if (!view) return 1.0f;
        D3D11_SHADER_RESOURCE_VIEW_DESC sampled{};
        view->GetDesc(&sampled);
        if (sampled.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) return 1.0f;
        Microsoft::WRL::ComPtr<ID3D11Resource> image;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        view->GetResource(&image);
        if (!image || FAILED(image.As(&texture))) return 1.0f;
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        const auto mip = std::min<UINT>(31u, sampled.Texture2D.MostDetailedMip);
        return float(std::max<UINT>(1u, desc.Width >> mip)) / float(std::max<UINT>(1u, desc.Height >> mip));
    }

    // Keep the whole image inside a square cell without cropping or stretching it.
    inline constexpr std::pair<float, float> FitPreview(float extent, float aspect)
    {
        return aspect > 1.0f ? std::pair{extent, extent / aspect} : std::pair{extent * aspect, extent};
    }

    struct Material
    {
        std::string name;
        std::string label;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> preview;
        float previewAspect = TextureAspect(preview.Get());  // computed once per catalog publication
    };

    inline constexpr std::string_view RUSH_MAP = "mp_paintball";
    inline constexpr std::array CHANNELS{"Diffuse", "Normal"};
    inline constexpr std::array SEMANTICS{2u, 5u};
    inline constexpr std::array RUSH_LABELS{
        std::pair{"wpc/pai_astroturf_01", "Arena turf"},
        std::pair{"wpc/pai_astroturf_01_trim", "Turf trim"},
        std::pair{"wpc/pai_glass_clear_model", "Arena glass"},
        std::pair{"wpc/pai_glass_clear_shatter_model", "Arena glass (shattered)"},
    };

    inline bool IsWorldMaterial(std::string_view name)
    {
        return name.size() > 4 && name.size() <= 128 && name.starts_with("wpc/") &&
               name.find_first_of("\0\r\n", 0, 3) == std::string_view::npos;
    }

    inline bool IsEditableWorldMaterial(std::string_view name)
    {
        return IsWorldMaterial(name) && name.find("decal") == name.npos &&
               !name.starts_with("wpc/ao_") && !name.starts_with("wpc/sky") &&
               !name.starts_with("wpc/fx_");
    }

    inline constexpr std::string_view FILE_PREFIX = "file:";

    inline bool IsLocalTexture(std::string_view value)
    {
        if (!value.starts_with(FILE_PREFIX))
            return false;
        value.remove_prefix(FILE_PREFIX.size());
        return value.size() > 3 && value.size() <= 32767 &&
               ((value[0] >= 'A' && value[0] <= 'Z') || (value[0] >= 'a' && value[0] <= 'z')) &&
               value[1] == ':' && (value[2] == '/' || value[2] == '\\') &&
               value.find_first_of("\0\r\n", 0, 3) == std::string_view::npos;
    }

    inline bool IsGlass(std::string_view name)
    {
        return name.find("glass") != std::string_view::npos;
    }

    inline std::string Label(std::string_view map, std::string_view name)
    {
        if (map == RUSH_MAP)
            for (const auto& [asset, label] : RUSH_LABELS)
                if (name == asset)
                    return label;
        return std::string(name.substr(4));
    }

    struct GlassStyle
    {
        std::array<float, 3> tint{1.0f, 1.0f, 1.0f};
        float opacity = 1.0f;
        bool operator==(const GlassStyle&) const = default;
    };

    struct Edit
    {
        std::string material;
        std::array<std::string, CHANNELS.size()> replacements;
        GlassStyle style;
    };

    // Restore the optical treatment without discarding either texture assignment.
    inline bool RestoreGlassStyle(Edit& edit)
    {
        if (!IsGlass(edit.material) || edit.style == GlassStyle{})
            return false;
        edit.style = {};
        return true;
    }

    struct Document
    {
        std::string map;
        std::vector<Edit> edits;
    };

    using View = Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;
    struct Binding
    {
        View original;
        View replacement;
        GlassStyle style;
    };
    using Bindings = std::vector<Binding>;

    struct Catalog
    {
        std::string map;
        std::string focused;
        std::vector<Material> materials;
        std::array<View, CHANNELS.size()> originals;
        std::array<std::vector<Material>, CHANNELS.size()> choices;
        std::array<std::string, CHANNELS.size()> status;
        std::uint64_t publishedRevision{};
    };

    // The glass treatment is keyed to the diffuse view. A normal map alone is not a target.
    // A loaded target is necessary, not proof that a compatible glass pass has actually drawn.
    inline bool CanAuthorGlassStyle(const Catalog& catalog, std::string_view replay)
    {
        return !replay.empty() && IsGlass(catalog.focused) && catalog.originals[0].Get() != nullptr;
    }

    struct Snapshot
    {
        Document document;
        std::shared_ptr<const Catalog> catalog;
        std::string focused;
        std::uint64_t revision{};
    };
    inline std::mutex settingsMutex;
    inline Snapshot settings;
    inline std::atomic<std::uint64_t> revision{};
    inline std::atomic<bool> active{};
    inline std::atomic<bool> catalogRequested{};
    inline std::atomic<std::shared_ptr<const Bindings>> bindings;

    inline Snapshot Read()
    {
        std::lock_guard lock(settingsMutex);
        return settings;
    }

    // The viewport only needs immutable names, not a copy of every authored edit each frame.
    inline std::shared_ptr<const Catalog> CatalogForPick(std::string_view map)
    {
        std::lock_guard lock(settingsMutex);
        if (settings.catalog && settings.catalog->map == map && settings.catalog->publishedRevision == settings.revision)
            return settings.catalog;
        catalogRequested.store(true);
        return {};
    }

    inline void Focus(std::string material)
    {
        if (!material.empty() && !IsWorldMaterial(material))
            return;
        std::lock_guard lock(settingsMutex);
        settings.focused = std::move(material);
        catalogRequested.store(true);
    }

    inline void Suspend()
    {
        active.store(false);
        bindings.store(nullptr);
    }

    inline void SetDocument(Document document)
    {
        std::lock_guard lock(settingsMutex);
        Suspend();
        settings.document = std::move(document);
        settings.focused.clear();
        settings.catalog.reset();
        revision.store(++settings.revision);
    }

    inline void Clear() { SetDocument({}); }

    inline constexpr std::size_t MAX_EDITED_MATERIALS = 128;

    inline bool IsEmpty(const Edit& edit)
    {
        return std::ranges::all_of(edit.replacements, [](const auto& value) { return value.empty(); }) &&
               edit.style == GlassStyle{};
    }

    inline bool SaveEdit(std::string_view map, Edit edit)
    {
        if (!IsWorldMaterial(edit.material))
            return false;
        std::lock_guard lock(settingsMutex);
        auto& doc = settings.document;
        if (doc.map != map)
        {
            // No view published for the old map can describe the new edit scope.
            Suspend();
            settings.catalog.reset();
            doc = {std::string(map), {}};
        }
        const auto existing = std::ranges::find(doc.edits, edit.material, &Edit::material);
        if (IsEmpty(edit))
        {
            if (existing != doc.edits.end())
            {
                doc.edits.erase(existing);
                if (doc.edits.empty())
                    Suspend();  // Last restore: subsequent draws must use game textures immediately.
            }
        }
        else if (existing != doc.edits.end())
            *existing = std::move(edit);
        else if (doc.edits.size() < MAX_EDITED_MATERIALS)
            doc.edits.push_back(std::move(edit));
        else
            return false;
        revision.store(++settings.revision);
        return true;
    }

    inline nlohmann::json ToJson()
    {
        const auto document = Read().document;
        if (document.edits.empty())
            return nlohmann::json::object();
        auto slots = nlohmann::json::array();
        for (const auto& edit : document.edits)
        {
            for (std::size_t slot = 0; slot < CHANNELS.size(); ++slot)
                if (!edit.replacements[slot].empty())
                    slots.push_back({{"material", edit.material}, {"semantic", SEMANTICS[slot]},
                                     {"replacement", edit.replacements[slot]}});
            if (edit.style != GlassStyle{})
                slots.push_back({{"material", edit.material}, {"tint", edit.style.tint},
                                 {"opacity", edit.style.opacity}});
        }
        return {{"map", document.map}, {"slots", std::move(slots)}};
    }

    inline float ReadUnit(const nlohmann::json& source)
    {
        if (source.is_number())
        {
            const float value = source.get<float>();
            if (std::isfinite(value))
                return std::clamp(value, 0.0f, 1.0f);
        }
        return 1.0f;
    }

    inline void LoadJson(const nlohmann::json& source)
    {
        Document document;
        if (source.is_object() && source.contains("map") && source["map"].is_string() &&
            source.contains("slots") && source["slots"].is_array())
        {
            document.map = source["map"].get<std::string>();
            for (const auto& item : source["slots"])
            {
                if (!item.is_object() || !item.contains("material") || !item["material"].is_string())
                    continue;
                const auto& material = item["material"].get_ref<const std::string&>();
                if (!IsWorldMaterial(material))
                    continue;
                const auto existing = std::ranges::find(document.edits, material, &Edit::material);
                const bool isNew = existing == document.edits.end();
                if (isNew && document.edits.size() >= MAX_EDITED_MATERIALS)
                    continue;  // Later slots may still belong to materials that already fit.
                Edit incoming;
                auto& slotEdit = isNew ? incoming : *existing;
                if (item.contains("semantic") && item.contains("replacement") && item["replacement"].is_string())
                {
                    const auto& donor = item["replacement"].get_ref<const std::string&>();
                    if ((IsWorldMaterial(donor) && donor != material) || IsLocalTexture(donor))
                        for (std::size_t slot = 0; slot < CHANNELS.size(); ++slot)
                            if (item["semantic"] == SEMANTICS[slot])
                                slotEdit.replacements[slot] = donor;
                }
                if (IsGlass(material))
                {
                    if (item.contains("tint") && item["tint"].is_array() && item["tint"].size() == 3)
                        for (std::size_t channel = 0; channel < 3; ++channel)
                            slotEdit.style.tint[channel] = ReadUnit(item["tint"][channel]);
                    if (item.contains("opacity"))
                        slotEdit.style.opacity = ReadUnit(item["opacity"]);
                }
                if (isNew && !IsEmpty(incoming))
                {
                    incoming.material = material;
                    document.edits.push_back(std::move(incoming));
                }
            }
        }
        std::erase_if(document.edits, IsEmpty);
        SetDocument(std::move(document));
    }

    // A draw exposes image views, not a unique world polygon. Conflicting requests for
    // one atlas cannot be distinguished here; leave that atlas untouched, independent
    // of edit order. Other, unambiguous images can still be replaced in the same draw.
    inline Bindings ResolveSharedViews(Catalog& catalog, Bindings candidates)
    {
        const auto byImage = [](const Binding& a, const Binding& b) {
            return std::less<ID3D11ShaderResourceView*>{}(a.original.Get(), b.original.Get());
        };
        std::sort(candidates.begin(), candidates.end(), byImage);
        Bindings result;
        result.reserve(candidates.size());
        for (auto first = candidates.begin(); first != candidates.end();)
        {
            const auto last = std::find_if(first + 1, candidates.end(), [&](const Binding& entry) {
                return entry.original.Get() != first->original.Get();
            });
            if (first->original)
            {
                const bool conflict = std::any_of(first + 1, last, [&](const Binding& entry) {
                    return entry.replacement.Get() != first->replacement.Get() || entry.style != first->style;
                });
                if (conflict)
                {
                    for (std::size_t slot = 0; slot < catalog.originals.size(); ++slot)
                        if (catalog.originals[slot].Get() == first->original.Get())
                            catalog.status[slot] = "Conflicting edits on a shared texture; original kept";
                }
                else if (first->replacement || first->style != GlassStyle{})
                    result.push_back(std::move(*first));
            }
            first = last;
        }
        return result;
    }

    inline void Publish(std::uint64_t expected, Catalog catalog, Bindings checked)
    {
        checked = ResolveSharedViews(catalog, std::move(checked));
        const auto resolved = checked.empty() ? nullptr : std::make_shared<const Bindings>(std::move(checked));
        std::lock_guard lock(settingsMutex);
        if (settings.revision != expected || settings.focused != catalog.focused)
            return;
        catalog.publishedRevision = expected;
        settings.catalog = std::make_shared<const Catalog>(std::move(catalog));
        bindings.store(resolved);
        active.store(resolved != nullptr);
    }

    inline std::shared_ptr<const Bindings> ForDraw()
    {
        return active.load(std::memory_order_relaxed) ? bindings.load() : nullptr;
    }

    inline bool Compatible(ID3D11ShaderResourceView* original, ID3D11ShaderResourceView* replacement)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC from{}, to{};
        original->GetDesc(&from);
        replacement->GetDesc(&to);
        if (from.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || from.ViewDimension != to.ViewDimension ||
            from.Format != to.Format)
            return false;
        Microsoft::WRL::ComPtr<ID3D11Device> fromDevice, toDevice;
        original->GetDevice(&fromDevice);
        replacement->GetDevice(&toDevice);
        return fromDevice.Get() == toDevice.Get();
    }

    struct Applied
    {
        std::uint32_t slots = 0;
        GlassStyle style{};
        bool conflictingStyles = false;
    };

    template <std::size_t Slots>
    Applied ApplyBoundTextures(ID3D11DeviceContext* context, ID3D11ShaderResourceView* (&original)[Slots],
                               const Bindings& checked)
    {
        static_assert(Slots <= 32);
        context->PSGetShaderResources(0, static_cast<UINT>(Slots), original);
        Applied applied;
        for (UINT slot = 0; slot < Slots; ++slot)
        {
            if (!original[slot])
                continue;
            for (const auto& binding : checked)
            {
                if (binding.original.Get() != original[slot])
                    continue;
                if (auto replacement = binding.replacement.Get())
                {
                    context->PSSetShaderResources(slot, 1, &replacement);
                    applied.slots |= 1u << slot;
                }
                if (binding.style != GlassStyle{})
                {
                    applied.conflictingStyles |= applied.style != GlassStyle{} && applied.style != binding.style;
                    applied.style = binding.style;
                }
                break;
            }
        }
        return applied;
    }

    // Scale the color contribution only when the existing blend can express it exactly.
    inline bool GlassBlend(D3D11_BLEND_DESC& desc, std::array<float, 4>& factor, const GlassStyle& style)
    {
        auto& target = desc.RenderTarget[0];
        if (style == GlassStyle{} || desc.AlphaToCoverageEnable || desc.IndependentBlendEnable ||
            !target.BlendEnable || target.BlendOp != D3D11_BLEND_OP_ADD)
            return false;
        if (target.SrcBlend == D3D11_BLEND_ONE && target.DestBlend == D3D11_BLEND_ONE)
        {
            target.SrcBlend = D3D11_BLEND_BLEND_FACTOR;
            for (std::size_t i = 0; i < 3; ++i)
                factor[i] = style.tint[i] * style.opacity;
            return true;
        }
        if (target.SrcBlend != D3D11_BLEND_BLEND_FACTOR || target.DestBlend != D3D11_BLEND_INV_BLEND_FACTOR)
            return false;
        for (std::size_t i = 0; i < 3; ++i)
            factor[i] *= style.tint[i] * style.opacity;
        return true;
    }

    class ScopedGlassBlend
    {
    public:
        explicit ScopedGlassBlend(ID3D11DeviceContext* context) : context(context) {}
        ScopedGlassBlend(const ScopedGlassBlend&) = delete;
        ScopedGlassBlend& operator=(const ScopedGlassBlend&) = delete;
        ~ScopedGlassBlend()
        {
            if (changed)
                context->OMSetBlendState(original.Get(), factor.data(), mask);
        }

        bool Apply(const GlassStyle& style)
        {
            if (changed || style == GlassStyle{})
                return false;
            context->OMGetBlendState(&original, factor.data(), &mask);
            if (!original)
                return false;
            D3D11_BLEND_DESC description{};
            original->GetDesc(&description);
            auto adjusted = factor;
            if (!GlassBlend(description, adjusted, style))
                return false;
            std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets{};
            context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
            const bool singleTarget = targets.front() && std::none_of(targets.begin() + 1, targets.end(),
                [](const auto* target) { return target != nullptr; });
            for (auto* target : targets)
                if (target)
                    target->Release();
            if (!singleTarget)
                return false;
            Microsoft::WRL::ComPtr<ID3D11Device> owner;
            context->GetDevice(&owner);
            Microsoft::WRL::ComPtr<ID3D11BlendState> modified;
            if (!owner || FAILED(owner->CreateBlendState(&description, &modified)))
                return false;
            context->OMSetBlendState(modified.Get(), adjusted.data(), mask);
            changed = true;
            return true;
        }

    private:
        ID3D11DeviceContext* context;
        Microsoft::WRL::ComPtr<ID3D11BlendState> original;
        std::array<float, 4> factor{};
        UINT mask = 0;
        bool changed = false;
    };
}
