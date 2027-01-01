#pragma once
#include "Nexifly/Components/RushPinLinks.hpp"
#include "Types/Actor.hpp"
#include <algorithm>
#include <limits>
#include <set>

namespace IWXMVM::Components::RushStockGroup
{
    namespace R = RushPinLinks;
    using Source = Types::BakedPropSource;
    inline R::Pose Pose(glm::vec3 pos, glm::vec3 a, float scale) {
        return {{pos.x,pos.y,pos.z},{a.x,a.y,a.z},scale};
    }
    inline R::Pose Rest(const Source& s) {
        return s.originalPose ? Pose(s.position,s.originalPose->angles,s.originalPose->scale)
                              : R::Pose{{},{},std::numeric_limits<float>::quiet_NaN()};
    }
    inline R::Pose Current(const Types::Actor& a) {
        const auto& p=*a.placedProp;
        return Pose(a.position,{p.pitch,a.yaw,p.roll},p.scale);
    }
    inline const R::Pattern* Pattern(const Source& s) { return R::Identify(s.world,s.model,Rest(s)); }
    struct Evidence {
        Source body;
        std::array<Source,6> pins{};
        std::size_t count=0;
        const char* error=nullptr;
    };

    // Only normal editor hits or an existing authenticated record. Never a nearby model
    // or an ordinal from the offline map export. Do not create/edit scene rows here.
    template<class Probe, class Live>
    Evidence Gather(const std::vector<Types::Actor>& scene, const Source& body, Probe probe, Live live) {
        Evidence e; e.body=body;
        const auto fail=[&](const char* why) { e.error=why; e.count=0; return e; };
        const auto* p=Pattern(body);
        if (!p || body.parentIndex || !live(body)) return fail("Stock body no longer matches Rush.");
        std::set<std::uint32_t> seen{body.index};
        for (std::size_t i=0;i<p->count;++i) {
            std::optional<Source> one;
            for (const auto& a:scene) {
                if (!a.placedProp || !a.placedProp->replacesMapProp) continue;
                const auto& s=*a.placedProp->replacesMapProp;
                if (s.world!=body.world || R::Name(s.model)!=R::Pin || !R::Matches(Rest(s),p->pins[i])) continue;
                if (one) return fail("Duplicate stock pin. Nothing moved.");
                one=s;
            }
            if (!one) one=probe(p->pins[i]);
            if (!one || one->world!=body.world || R::Name(one->model)!=R::Pin ||
                !R::Matches(Rest(*one),p->pins[i]) || !seen.insert(one->index).second || !live(*one))
                return fail("Not all ground pins could be identified. Nothing moved.");
            e.pins[e.count++]=*one;
        }
        return e;
    }

    // Reparent keeps the current world pose. Auto-linking loose straps here would
    // move their existing world pose, unlike the explicit Link and align action.
    inline const char* ReparentUnavailable(const Types::Actor& actor, const std::vector<Types::Actor>& scene,
                                           std::optional<std::uint32_t> next) {
        if (!next || !actor.placedProp || !actor.placedProp->replacesMapProp) return nullptr;
        const auto& body=*actor.placedProp->replacesMapProp;
        const auto* pattern=Pattern(body);
        if (!pattern || body.parentIndex==next) return nullptr;
        const auto reason=body.parentIndex
            ? "Unlink the current parent, then link the ground pins."
            : "Link the ground pins before choosing a parent.";
        std::set<std::uint32_t> seen{body.index};
        for (std::size_t i=0;i<pattern->count;++i) {
            const Source* pin=nullptr;
            for (const auto& row:scene) {
                if (!row.placedProp || !row.placedProp->replacesMapProp) continue;
                const auto& p=*row.placedProp;
                const auto& s=*p.replacesMapProp;
                if (s.world!=body.world || R::Name(s.model)!=R::Pin ||
                    !R::Matches(Rest(s),pattern->pins[i])) continue;
                if (pin || s.parentIndex!=body.index || p.IsImage() || !p.externalObj.empty() || p.model!=s.model)
                    return reason;
                pin=&s;
            }
            if (!pin || !seen.insert(pin->index).second) return reason;
            // A second claim to the same draw index is ambiguous even if its saved
            // model/pose would not have matched the measured strap.
            const auto owners=std::ranges::count_if(scene,[&](const Types::Actor& row) {
                if (!row.placedProp || !row.placedProp->replacesMapProp) return false;
                const auto& s=*row.placedProp->replacesMapProp;
                return s.world==pin->world && s.index==pin->index;
            });
            if (owners!=1) return reason;
        }
        return nullptr;
    }

    inline bool Changed(const Types::Actor& a, const Types::Actor& b) {
        if (!a.placedProp || !b.placedProp) return false;
        const auto& p=*a.placedProp; const auto& q=*b.placedProp;
        return a.hidden!=b.hidden || a.position!=b.position || a.yaw!=b.yaw ||
               p.pitch!=q.pitch || p.roll!=q.roll || p.scale!=q.scale;
    }
    struct Batch { std::vector<Types::Actor> scene; std::uint32_t next=0; const char* error=nullptr; };

    // Build the entire change off-scene. Actor IDs start at the editor's monotonic allocator,
    // not max(scene); prop IDs also exclude tracks whose owner was removed. No partial publish.
    template<class Make, class Live>
    Batch Plan(const Evidence& e, const Types::Actor& edit, const std::vector<Types::Actor>& old,
               std::uint32_t next, const std::set<std::uint32_t>& keyed, std::uint32_t tick, Make make, Live live) {
        const auto fail=[](const char* s){Batch b;b.error=s;return b;};
        const auto* pattern=Pattern(e.body);
        if (e.error || !pattern || e.count!=pattern->count || !edit.placedProp || !edit.placedProp->replacesMapProp ||
            !edit.placedProp->replacesMapProp->Matches(e.body)) return fail("Ground pins unavailable. Nothing moved.");
        const auto& q=*edit.placedProp;
        if (q.model!=e.body.model || q.replacesMapProp->parentIndex || q.IsImage() || !q.externalObj.empty() ||
            keyed.contains(q.id) || tick<q.start || tick>=q.end || !live(e.body))
            return fail("The stock body changed. Nothing moved.");
        if (std::ranges::count(old,edit.id,&Types::Actor::id)!=1) return fail("Ambiguous scene ID. Nothing moved.");
        std::size_t owners=0;
        std::uint32_t maxProp=keyed.empty()?0:*keyed.rbegin();
        for (const auto& a:old) {
            if (!a.placedProp) continue;
            maxProp=std::max(maxProp,a.placedProp->id);
            if (!a.placedProp->replacesMapProp) continue;
            const auto& s=*a.placedProp->replacesMapProp;
            if (s.world!=e.body.world) continue;
            if (s.index==e.body.index || Pattern(s)==pattern) {
                if (a.id!=edit.id || !s.Matches(e.body) || ++owners>1) return fail("Ambiguous stock body. Nothing moved.");
            }
        }
        if (owners!=1) return fail("Stock body unavailable.");
        Batch batch{old,next};
        std::set<std::uint32_t> seen{e.body.index};
        for (std::size_t i=0;i<e.count;++i) {
            const auto& s=e.pins[i];
            if (s.world!=e.body.world || R::Name(s.model)!=R::Pin || !R::Matches(Rest(s),pattern->pins[i]) ||
                !seen.insert(s.index).second || !live(s)) return fail("Stock pin changed. Nothing moved.");
            Types::Actor* existing=nullptr;
            for (auto& a:batch.scene) {
                if (!a.placedProp || !a.placedProp->replacesMapProp) continue;
                auto& p=*a.placedProp; auto& id=*p.replacesMapProp;
                if (id.world!=s.world || (id.index!=s.index &&
                    !(R::Name(id.model)==R::Pin && R::Matches(Rest(id),pattern->pins[i])))) continue;
                if (existing || !id.Matches(s) || !R::Matches(Rest(id),pattern->pins[i]) ||
                    a.hidden || !R::Matches(Current(a),Rest(id)) || p.model!=id.model || keyed.contains(p.id) ||
                    p.IsImage() || !p.externalObj.empty() || tick<p.start || tick>=p.end ||
                    (id.parentIndex && *id.parentIndex!=e.body.index)) return fail("A ground pin has its own edit. Nothing moved.");
                existing=&a;
            }
            if (!existing) {
                if (!batch.next || batch.next==UINT32_MAX || maxProp==UINT32_MAX ||
                    std::ranges::find(batch.scene,batch.next,&Types::Actor::id)!=batch.scene.end())
                    return fail("No free scene ID. Nothing moved.");
                auto a=make(s,q.start,q.end);
                unsigned display=1;
                do {a.name="Ground pin "+std::to_string(display++);}
                while (std::ranges::find(batch.scene,a.name,&Types::Actor::name)!=batch.scene.end());
                a.id=batch.next++; a.placedProp->id=++maxProp;
                a.placedProp->replacesMapProp=s;
                existing=&batch.scene.emplace_back(std::move(a));
            }
            existing->placedProp->replacesMapProp->parentIndex=e.body.index;
        }
        const auto owner=std::ranges::find(batch.scene,edit.id,&Types::Actor::id);
        if (owner==batch.scene.end()) return fail("Stock body disappeared.");
        *owner=edit;
        return batch;
    }
}
