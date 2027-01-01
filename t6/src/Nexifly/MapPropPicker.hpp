#pragma once
#include "Addresses.hpp"
#include "Components/Props.hpp"
#include "Nexifly/Components/LightSurface.hpp"
#include "GameInterface.hpp"
#include "Props.hpp"
#include "Utilities/MathUtils.hpp"

namespace IWXMVM::T6::MapPropPicker
{
    namespace Detail
    {
        inline constexpr std::uintptr_t B1_WORLD = 0x035AE280;
        inline constexpr std::uintptr_t B1_LOD = 0x00499760;
        inline constexpr std::size_t DRAW_STRIDE = 0x98;
        inline constexpr std::size_t WORLD_DRAW_ARRAY = 0x36C;
        // The renderer caches &world->dpvs at 0x74ED56 and reads its first word as the draw count.
        inline constexpr std::size_t WORLD_STATIC_COUNT = 0x310;

        struct Instance
        {
            const std::uint8_t* draw;
            const std::uint8_t* model;
            bool operator==(const Instance&) const = default;
        };

        struct SuppressedDraw
        {
            Instance instance;
            // A material-only replacement at the original pose still owns the same picking geometry.
            bool geometryWithdrawn;
            bool operator==(const SuppressedDraw&) const = default;
        };

        struct HiddenWorld
        {
            const std::uint8_t* world = nullptr;
            const std::uint8_t* draws = nullptr;
            std::vector<SuppressedDraw> instances;
        };
        inline std::atomic<std::shared_ptr<const HiddenWorld>> hiddenWorld;

        // Use the published draw snapshot, but only ignore geometry that was actually hidden or moved.
        // A material-only redraw and an identical asset in another placement stay selectable.
        inline bool SuppressedForPick(const HiddenWorld* hidden, const std::uint8_t* world,
                                      const std::uint8_t* draws, Instance instance)
        {
            return hidden && hidden->world == world && hidden->draws == draws &&
                   std::ranges::any_of(hidden->instances, [&](const SuppressedDraw& entry) {
                       return entry.geometryWithdrawn && entry.instance == instance;
                   });
        }

        struct Pick
        {
            char name[256]{};
            char world[256]{};
            std::uint32_t index = 0;
            glm::vec3 position{};
            glm::mat3 axes{};
            float scale = 1.0f;
            float boundsDistance = 0.0f;
            const std::uint8_t* model = nullptr;
        };

        inline float DistanceToBounds(glm::vec3 eye, glm::vec3 ray, glm::vec3 mins, glm::vec3 maxs, float limit,
                                      bool allowInside = false)
        {
            float nearest = 0.0f;
            float farthest = limit;
            for (int axis = 0; axis < 3; ++axis)
            {
                if (!std::isfinite(mins[axis]) || !std::isfinite(maxs[axis]) || mins[axis] > maxs[axis])
                    return limit;
                if (std::abs(ray[axis]) < 0.00001f)
                {
                    if (eye[axis] < mins[axis] || eye[axis] > maxs[axis])
                        return limit;
                    continue;
                }
                auto enter = (mins[axis] - eye[axis]) / ray[axis];
                auto leave = (maxs[axis] - eye[axis]) / ray[axis];
                if (enter > leave)
                    std::swap(enter, leave);
                nearest = std::max(nearest, enter);
                farthest = std::min(farthest, leave);
                if (nearest > farthest)
                    return limit;
            }
            return nearest > 0.0f || (allowInside && farthest > 0.0f) ? nearest : limit;
        }

        template<typename T>
        inline T Read(const std::uint8_t* address, std::size_t offset)
        {
            T value{};
            std::memcpy(&value, address + offset, sizeof(value));
            return value;
        }

        inline bool ReadPlacement(const std::uint8_t* draw, glm::vec3& position, glm::mat3& axes, float& scale)
        {
            position = Read<glm::vec3>(draw, 0x4);
            axes = glm::mat3(Read<glm::vec3>(draw, 0x10), Read<glm::vec3>(draw, 0x1C),
                             Read<glm::vec3>(draw, 0x28));
            scale = Read<float>(draw, 0x34);
            const auto determinant = glm::determinant(axes);
            return std::isfinite(scale) && scale >= 0.1f && scale <= 10.0f &&
                   std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z) &&
                   std::isfinite(determinant) && std::abs(determinant - 1.0f) <= 0.05f;
        }

        template<std::size_t Size>
        inline bool CopyName(char (&result)[Size], const char* name)
        {
            if (!name)
                return false;
            for (std::size_t i = 0; i < Size; ++i)
            {
                result[i] = name[i];
                if (!result[i])
                    return i != 0;
            }
            return false;
        }

        // t6mpv43.exe R_AddStaticModelSurfaces (0x74DA90) indexes these visibility and draw arrays together.
        // The bounds array is one GfxStaticModelInst (mins, maxs, lighting origin) per static model.
        inline bool ReadPicks(std::uintptr_t worldAddress, glm::vec3 eye, glm::vec3 ray,
                              std::span<const std::uint32_t> excluded, const HiddenWorld* hidden,
                              std::vector<Pick>& candidates)
        {
            __try
            {
                const auto world = *reinterpret_cast<const std::uint8_t* const*>(worldAddress);
                if (!world)
                    return false;
                const auto count = Read<std::uint32_t>(world, WORLD_STATIC_COUNT);
                const auto visibility = Read<const std::uint8_t*>(world, 0x340);
                const auto bounds = Read<const std::uint8_t*>(world, 0x364);
                const auto draws = Read<const std::uint8_t*>(world, WORLD_DRAW_ARRAY);
                if (!count || count > UINT16_MAX || !visibility || !bounds || !draws)
                    return false;

                char worldName[256]{};
                if (!CopyName(worldName, Read<const char*>(world, 0)))
                    return false;
                constexpr float reach = 8192.0f;
                for (std::uint32_t index = 0; index < count; ++index)
                {
                    if (!visibility[index] || std::ranges::find(excluded, index) != excluded.end())
                        continue;
                    const auto instance = bounds + index * 0x24;
                    const auto distance = DistanceToBounds(eye, ray, Read<glm::vec3>(instance, 0),
                                                           Read<glm::vec3>(instance, 0xC), reach, true);
                    if (distance >= reach)
                        continue;
                    const auto draw = draws + index * DRAW_STRIDE;
                    Pick candidate;
                    if (!ReadPlacement(draw, candidate.position, candidate.axes, candidate.scale))
                        continue;
                    const auto model = Read<const std::uint8_t*>(draw, 0x38);
                    if (!model || SuppressedForPick(hidden, world, draws, {draw, model}) ||
                        !CopyName(candidate.name, Read<const char*>(model, 0)))
                        continue;
                    std::memcpy(candidate.world, worldName, sizeof(worldName));
                    candidate.index = index;
                    candidate.model = model;
                    candidate.boundsDistance = distance;
                    candidates.push_back(candidate);
                }
                return !candidates.empty();
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        inline float HitModel(const Pick& candidate, const Types::ModelMesh& mesh, glm::vec3 origin,
                              glm::vec3 direction, float closest, glm::vec3& normal)
        {
            const auto inverse = glm::inverse(candidate.axes) / candidate.scale;
            const auto localOrigin = inverse * (origin - candidate.position);
            // Applying the same transform to the ray vector keeps the returned parameter in world units.
            const auto localRay = inverse * direction;
            for (const auto& surface : mesh.surfaces)
                for (std::size_t i = 0; i + 2 < surface.positions.size(); i += 3)
                {
                    glm::vec2 uv;
                    float distance = 0.0f;
                    if (glm::intersectRayTriangle(localOrigin, localRay, surface.positions[i], surface.positions[i + 1],
                                                  surface.positions[i + 2], uv, distance) && distance > 0.0f && distance < closest)
                    {
                        closest = distance;
                        normal = Components::LightSurface::FaceNormal(
                            candidate.axes * (surface.positions[i + 1] - surface.positions[i]),
                            candidate.axes * (surface.positions[i + 2] - surface.positions[i]), direction);
                    }
                }
            return closest;
        }

        // Resolve the saved identity in the current world. The table index alone could select a different prop
        // on a different map, or on another version of the same map.
        inline bool Resolve(const std::uint8_t* world, const Types::BakedPropSource& source, Instance& instance)
        {
            __try
            {
                const auto map = Read<const char*>(world, 0);
                const auto draws = Read<const std::uint8_t*>(world, WORLD_DRAW_ARRAY);
                const auto count = Read<std::uint32_t>(world, WORLD_STATIC_COUNT);
                if (!map || std::strcmp(map, source.world.c_str()) != 0 || !draws || count > UINT16_MAX ||
                    source.index >= count)
                    return false;
                const auto draw = draws + source.index * DRAW_STRIDE;
                const auto model = Read<const std::uint8_t*>(draw, 0x38);
                const auto name = model ? Read<const char*>(model, 0) : nullptr;
                if (!name || std::strcmp(name, source.model.c_str()) != 0 ||
                    Read<glm::vec3>(draw, 0x4) != source.position)
                    return false;
                instance = {draw, model};
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        inline bool ReadOriginalPose(const Types::BakedPropSource& source, Types::BakedPropPose& result)
        {
            __try
            {
                const auto world = *reinterpret_cast<const std::uint8_t* const*>(B1_WORLD);
                Instance instance;
                if (!world || !Resolve(world, source, instance))
                    return false;
                glm::vec3 position;
                glm::mat3 axes;
                if (!ReadPlacement(instance.draw, position, axes, result.scale))
                    return false;
                result.angles = MathUtils::NearestAngles(axes, glm::vec3(0.0f));
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        // In B1's main static draw loop and the two shadow submission loops, a negative LOD skips the current
        // draw. The x86 call-site stack locals identify that instance independently of its XModel pointer.
        inline const std::uint8_t* DrawAtCall(std::uintptr_t caller, const std::uint8_t* stack,
                                              const std::uint8_t* draws)
        {
            __try
            {
                if (caller == 0x0074DC78 || caller == 0x0074E249)
                {
                    const auto originZ = Read<std::uintptr_t>(stack, caller == 0x0074DC78 ? 0x54 : 0x30);
                    return reinterpret_cast<const std::uint8_t*>(originZ - 0xC);
                }
                if (caller == 0x0074E4DA)
                {
                    const auto group = Read<const std::uint8_t*>(stack, 0x40);
                    const auto ordinal = Read<std::uint32_t>(stack, 0x48);
                    if (!group || ordinal >= Read<std::uint16_t>(group, 0x2))
                        return nullptr;
                    const auto indices = Read<const std::uint16_t*>(group, 0x8);
                    if (indices)
                        return draws + indices[ordinal] * DRAW_STRIDE;
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
            }
            return nullptr;
        }
    }

    inline bool Supported()
    {
        return GetGameAddresses().rgpWorld() == Detail::B1_WORLD &&
               GetGameAddresses().XModelGetLodForDist() == Detail::B1_LOD;
    }

    inline void ClearHidden()
    {
        Detail::hiddenWorld.store(nullptr);
    }

    // Resolve a single, explicit level of stock attachments. Evaluate from the source
    // pose every frame, so rewinding and repeated seeks cannot accumulate transforms.
    inline Types::Actor EvaluatePart(const Types::Actor& actor, const std::vector<Types::Actor>& scene,
                                     std::uint32_t tick, std::uint32_t keysTick)
    {
        return Components::Props::EvaluateStockPart(actor, scene, tick, keysTick);
    }

    inline void PublishHidden(const std::vector<Types::Actor>& scene, std::uint32_t tick, std::uint32_t keysTick,
                              const std::set<std::uint32_t>& materialDraws)
    {
        if (!Supported())
            return;
        const auto world = *reinterpret_cast<const std::uint8_t* const*>(Detail::B1_WORLD);
        if (!world)
        {
            ClearHidden();
            return;
        }
        std::vector<Detail::SuppressedDraw> instances;
        for (const auto& actor : scene)
        {
            const auto& prop = actor.placedProp;
            if (!prop || !prop->replacesMapProp || tick < prop->start || tick >= prop->end)
                continue;
            const bool geometryWithdrawn =
                Components::PropLogic::NeedsStockReplacement(EvaluatePart(actor, scene, tick, keysTick));
            if (!geometryWithdrawn && !materialDraws.contains(actor.id))
                continue;
            Detail::Instance instance;
            if (Detail::Resolve(world, *prop->replacesMapProp, instance))
                instances.push_back({instance, geometryWithdrawn});
        }
        const auto current = Detail::hiddenWorld.load();
        if (instances.empty())
        {
            if (current)
                ClearHidden();
            return;
        }
        const auto draws = Detail::Read<const std::uint8_t*>(world, Detail::WORLD_DRAW_ARRAY);
        if (current && current->world == world && current->draws == draws && current->instances == instances)
            return;
        Detail::hiddenWorld.store(std::make_shared<const Detail::HiddenWorld>(
            Detail::HiddenWorld{world, draws, std::move(instances)}));
    }

    inline bool IsHidden(std::uintptr_t caller, const void* stack, const std::uint8_t* model)
    {
        if (caller != 0x0074DC78 && caller != 0x0074E249 && caller != 0x0074E4DA)
            return false;
        const auto hidden = Detail::hiddenWorld.load();
        if (!hidden || hidden->world != *reinterpret_cast<const std::uint8_t* const*>(Detail::B1_WORLD))
            return false;
        const auto draw = Detail::DrawAtCall(caller, static_cast<const std::uint8_t*>(stack), hidden->draws);
        return draw && std::ranges::find(hidden->instances, Detail::Instance{draw, model},
                                         &Detail::SuppressedDraw::instance) != hidden->instances.end();
    }

    inline std::optional<GameInterface::MapPropHit> Pick(glm::vec3 origin, glm::vec3 direction,
                                                        std::span<const std::uint32_t> excluded = {},
                                                        bool visibleOnly = false)
    {
        const auto world = GetGameAddresses().rgpWorld();
        // Only use the observed B1 layout. Other builds can have the same fog signature but different renderer data.
        if (!Supported())
            return std::nullopt;
        const auto length = glm::length(direction);
        if (!std::isfinite(length) || length < 0.001f)
            return std::nullopt;

        const auto ray = direction / length;
        std::vector<Detail::Pick> candidates;
        const auto hidden = visibleOnly ? Detail::hiddenWorld.load() : nullptr;
        if (!Detail::ReadPicks(world, origin, ray, excluded, hidden.get(), candidates))
            return std::nullopt;
        std::ranges::stable_sort(candidates, {}, &Detail::Pick::boundsDistance);
        float closest = 8192.0f;
        const Detail::Pick* picked = nullptr;
        glm::vec3 normal{};
        std::map<const std::uint8_t*, std::optional<Types::ModelMesh>> meshes;
        for (const auto& candidate : candidates)
        {
            if (candidate.boundsDistance >= closest)
                break;
            auto [mesh, inserted] = meshes.try_emplace(candidate.model);
            if (inserted)
                mesh->second = Props::ReadStaticModelMesh(candidate.model);
            if (!mesh->second)
                continue;
            const auto distance = Detail::HitModel(candidate, *mesh->second, origin, ray, closest, normal);
            if (distance < closest)
            {
                closest = distance;
                picked = &candidate;
            }
        }
        if (!picked)
            return std::nullopt;
        const auto& result = *picked;
        const auto angles = MathUtils::NearestAngles(result.axes, glm::vec3(0.0f));
        return GameInterface::MapPropHit{result.name, result.position, angles, result.scale,
                                       {result.world, result.index, result.name, result.position,
                                        Types::BakedPropPose{angles, result.scale}}, closest, normal};
    }

    inline std::optional<Types::BakedPropPose> GetOriginalPose(const Types::BakedPropSource& source)
    {
        Types::BakedPropPose pose;
        return Supported() && Detail::ReadOriginalPose(source, pose) ? std::optional(pose) : std::nullopt;
    }

    namespace Detail
    {
        struct Surface
        {
            char material[256]{};
            std::uint32_t index = 0;
            bool triangleHit = false;
            float distance = 0.0f;
            glm::vec3 normal{};
        };

        struct WorldTriangles
        {
            const std::uint8_t* vertices = nullptr;
            const std::uint16_t* indices = nullptr;
            std::uint32_t vertexBytes = 0;
            std::uint32_t indexCount = 0;
        };

        inline WorldTriangles ReadWorldTriangles(const std::uint8_t* world)
        {
            // B1 caches GfxWorldDraw at world+0x18C (0x74ED2F). Its CPU mesh reader (0x755748)
            // takes indices from draw+0x3C and reads positions at vertexDataOffset0 + index*36.
            // Some renderer states retain only the GPU buffers.
            constexpr std::size_t DRAW = 0x18C;
            const auto count = Read<std::uint32_t>(world, DRAW + 0x1C);
            const auto bytes = Read<std::uint32_t>(world, DRAW + 0x20);
            const auto vertices = Read<const std::uint8_t*>(world, DRAW + 0x24);
            const auto indexCount = Read<std::uint32_t>(world, DRAW + 0x38);
            const auto indices = Read<const std::uint16_t*>(world, DRAW + 0x3C);
            if (!vertices || !indices || !count || count > 4000000 || !indexCount || indexCount > 12000000 ||
                bytes < count * 36 || bytes > 256u * 1024u * 1024u)
                return {};
            return {vertices, indices, bytes, indexCount};
        }

        inline float HitTriangles(const std::uint8_t* surface, const WorldTriangles& world, glm::vec3 origin, glm::vec3 ray,
                                  glm::vec3 mins, glm::vec3 maxs, float closest, glm::vec3& normal)
        {
            const auto vertexOffset = Read<std::uint32_t>(surface, 0xC);
            const auto vertexCount = Read<std::uint16_t>(surface, 0x28);
            const auto triCount = Read<std::uint16_t>(surface, 0x2A);
            const auto indexStart = Read<std::uint32_t>(surface, 0x2C);
            if (!triCount || indexStart >= world.indexCount || triCount * 3u > world.indexCount - indexStart ||
                vertexOffset >= world.vertexBytes)
                return closest;

            constexpr std::uint32_t STRIDE = 36;
            const auto localLimit = (world.vertexBytes - vertexOffset) / STRIDE;
            for (std::uint32_t triangle = 0; triangle < triCount; ++triangle)
            {
                glm::vec3 points[3];
                bool valid = true;
                for (std::uint32_t corner = 0; corner < 3; ++corner)
                {
                    const auto local = world.indices[indexStart + triangle * 3 + corner];
                    if (local >= localLimit || (vertexCount && local >= vertexCount))
                    {
                        valid = false;
                        break;
                    }
                    const auto position = Read<glm::vec3>(world.vertices, vertexOffset + local * STRIDE);
                    // Verify the CPU vertices against the native renderer's known surface bounds.
                    if (!glm::all(glm::greaterThanEqual(position, mins - glm::vec3(1.0f))) ||
                        !glm::all(glm::lessThanEqual(position, maxs + glm::vec3(1.0f))))
                    {
                        valid = false;
                        break;
                    }
                    points[corner] = position;
                }
                glm::vec2 barycentric;
                float distance = 0.0f;
                if (valid && glm::intersectRayTriangle(origin, ray, points[0], points[1], points[2], barycentric, distance) &&
                    distance > 0.0f && distance < closest)
                {
                    closest = distance;
                    normal = Components::LightSurface::FaceNormal(points[1] - points[0], points[2] - points[0], ray);
                }
            }
            return closest;
        }

        inline bool ReadSurface(glm::vec3 origin, glm::vec3 ray, std::span<const std::uint32_t> excluded,
                                Surface& result)
        {
            __try
            {
                const auto world = *reinterpret_cast<const std::uint8_t* const*>(B1_WORLD);
                if (!world)
                    return false;
                // R_AddBspSurfaces (0x76DE80) reads one packed visibility byte per index at +0x34C and
                // uses the 0x50-byte records at +0x368. The material pointer follows srfTriangles_t.
                const auto total = Read<std::uint32_t>(world, 0x10);
                const auto count = Read<std::uint32_t>(world, 0x314);
                const auto visibility = Read<const std::uint8_t*>(world, 0x34C);
                const auto surfaces = Read<const std::uint8_t*>(world, 0x368);
                if (!count || count > total || total > 200000 || !visibility || !surfaces)
                    return false;

                const auto triangles = ReadWorldTriangles(world);
                float closest = 8192.0f;
                const std::uint8_t* picked = nullptr;
                for (std::uint32_t index = 0; index < count; ++index)
                {
                    if (!visibility[index] || std::ranges::find(excluded, index) != excluded.end())
                        continue;
                    const auto surface = surfaces + index * 0x50;
                    const auto mins = Read<glm::vec3>(surface, 0x38);
                    const auto maxs = Read<glm::vec3>(surface, 0x44);
                    // A free camera can start inside these bounds. Only forward triangles can decide
                    // a hit from there, so a bounds-only estimate must still start outside.
                    const auto bounds = DistanceToBounds(origin, ray, mins, maxs, closest, triangles.vertices != nullptr);
                    if (bounds >= closest)
                        continue;
                    const auto distance = triangles.vertices ? HitTriangles(surface, triangles, origin, ray, mins, maxs, closest, result.normal)
                                                             : bounds;
                    if (distance < closest)
                    {
                        closest = distance;
                        picked = surface;
                        result.index = index;
                    }
                }
                if (!picked)
                    return false;
                const auto material = Read<const std::uint8_t*>(picked, 0x30);
                result.triangleHit = triangles.vertices != nullptr;
                result.distance = closest;
                return material && CopyName(result.material, Read<const char*>(material, 0));
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }
    }

    inline std::optional<GameInterface::MapSurfaceHit> InspectSurface(glm::vec3 origin, glm::vec3 direction,
                                                                         std::span<const std::uint32_t> excluded = {})
    {
        const auto length = glm::length(direction);
        if (!Supported() || !std::isfinite(length) || length < 0.001f)
            return std::nullopt;
        Detail::Surface hit;
        if (!Detail::ReadSurface(origin, direction / length, excluded, hit))
            return std::nullopt;
        return GameInterface::MapSurfaceHit{hit.material, hit.index, hit.triangleHit, hit.distance, hit.normal};
    }
}
