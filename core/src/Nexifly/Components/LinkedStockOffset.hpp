#pragma once
#include "Nexifly/Components/PropAssemblyScene.hpp"

namespace IWXMVM::Components::LinkedStockOffset
{
    // Ordinary linking intentionally keeps a part where it is. If the owner
    // already moved, this explicit action reapplies the authored map offset
    // for exactly the picked, linked child. Never infer membership here.
    template<class ValidateLive>
    const char* UseMapOffset(Types::Actor& child, const std::vector<Types::Actor>& scene,
                             std::uint32_t tick, std::uint32_t keysTick, PropAssemblyScene::Sampler sample,
                             PropAssemblyScene::HasKeys hasKeys, ValidateLive&& current)
    {
        namespace A = PropAssemblyScene;
        if (!child.placedProp || !child.placedProp->replacesMapProp)
            return "Select a linked stock part.";
        auto& p = *child.placedProp;
        const auto& s = *p.replacesMapProp;
        if (!s.parentIndex || !s.originalPose || s.world.empty() || p.IsImage() || !p.externalObj.empty() ||
            p.model != s.model || child.hidden || tick < p.start || tick >= p.end || hasKeys(p.id))
            return "Choose a visible, linked stock part without a replacement model or motion keys.";

        const auto items = A::Describe(scene);
        const auto chain = StockAssemblyGraph::Index(items).Walk({s.world,s.index},s.parentIndex);
        if (chain.end != StockAssemblyGraph::End::Root || chain.items.empty())
            return "The parent chain is incomplete or ambiguous.";
        if (!current(s)) return "The picked part no longer matches this map.";
        for (const auto index : chain.items)
            if (!current(*scene[index].placedProp->replacesMapProp))
                return "A linked parent no longer matches this map.";

        const auto target = A::Detail::FindBinding(child,*s.parentIndex,scene,tick,keysTick,sample);
        if (!target || target->hidden) return "The parent is not available at this frame.";
        const auto& native = *s.originalPose;
        const PropAssemblyMotion::Pose rest{s.position, MathUtils::AnglesToAxis(native.angles), native.scale};
        const auto placed = PropAssemblyMotion::Remap(rest,target->original,target->current);
        if (!placed || placed->scale < ActorLogic::MIN_PROP_SCALE || placed->scale > ActorLogic::MAX_PROP_SCALE)
            return "The result is outside the supported transform range.";
        // Actor records store bases in original map-space; evaluation adds the parent's
        // current delta, including any ancestors, exactly once.
        A::Detail::StoreAssemblyPose(child,rest);
        return nullptr;
    }
}
