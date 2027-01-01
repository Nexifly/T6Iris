#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include "Nexifly/Components/PropFloor.hpp"
#include "Nexifly/Types/MaterialUv.hpp"
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <glm/glm.hpp>

namespace IWXMVM::Types { struct AnimationPose; }
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;

namespace IWXMVM::Components::ExternalMesh { struct Mesh; }

namespace IWXMVM::Components::ExternalPropRenderer
{
    struct Instance
    {
        std::filesystem::path source;
        glm::vec3 origin;
        glm::mat3 axes;
        float scale;
        std::map<std::string, std::array<float, 3>> materialTints;
        std::map<std::string,std::filesystem::path> materialTextures;
        std::shared_ptr<const Types::AnimationPose> basePose, upperPose;
        std::map<std::string, float> materialOpacity;
        std::map<std::string, std::pair<std::filesystem::path, float>> materialNormals;
        Types::MaterialUv::Overrides materialUv;
        std::uint64_t previewSoloTrack = 0;
    };

    struct View
    {
        glm::vec3 origin;
        glm::mat3 axes; // forward, left, up
        float tanHalfFovX, tanHalfFovY, zNear;
        bool reversed;
    };

    // The scene thread publishes keyed placements. Import and relink use SetAsset to
    // replace all instances of the same source, including a previous failed import.
    void Publish(std::vector<Instance> instances);
    void ResetScene();
    void SetAsset(const std::filesystem::path& path, std::shared_ptr<const ExternalMesh::Mesh> mesh);
    // CPU bind-geometry bounds retained as six floats once the upload releases mesh storage.
    std::optional<PropFloor::Box> LocalBounds(const std::filesystem::path& path);
    std::string Status(const std::filesystem::path& path);
    std::vector<std::string> MaterialNames(const std::filesystem::path& path);
    // This checks a renderer-confirmed resident authored texture, not a promise inferred from the file name.
    bool HasAuthoredNormal(const std::filesystem::path& source, std::string_view material);
    bool HasInstances();

    // Render thread only. A successful draw returns hardware depth including the props,
    // valid until ReleaseDevice or the next draw. The game's own depth stays intact.
    ID3D11ShaderResourceView* Draw(ID3D11Device* device, ID3D11DeviceContext* context,
                                  ID3D11RenderTargetView* target, ID3D11ShaderResourceView* worldDepth,
                                  const View& view, std::uint64_t previewSoloTrack);
    void NewFrame();
    void ReleaseDevice();
}
