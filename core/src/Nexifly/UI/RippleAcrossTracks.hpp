#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace RipplePlan {
enum class Error { None, InvalidRange, FilmBoundary, LockedRow, LinkedClip, ProtectedMark, CrossingClip };
struct Clip {
    std::uint32_t start, end;
    bool included, locked, linked;
    std::uint32_t row = 0;
};
struct Move { std::size_t index; std::uint32_t start, end; };
struct Result { Error error; std::vector<Move> moves{}; };

// end is exclusive. A clip crossing a pinned mark already is allowed only if neither edge
// crosses it during this drag. The dragged clip is edited separately by the native trim path.
inline Result Plan(std::span<const Clip> clips, std::span<const std::uint32_t> pins,
                   std::uint32_t oldEdge, std::uint32_t newEdge, std::uint32_t rangeEnd) {
    if(oldEdge > rangeEnd || newEdge > rangeEnd) return {Error::InvalidRange};
    const auto delta = static_cast<std::int64_t>(newEdge) - oldEdge;
    if(!delta) return {Error::None};
    auto crosses = [&](std::uint32_t edge, std::int64_t target) {
        for (const auto mark : pins)
            if ((edge < mark && target >= mark) || (edge >= mark && target < mark)) return true;
        return false;
    };
    if(crosses(oldEdge,newEdge)) return {Error::ProtectedMark};
    Result result{Error::None};
    for(std::size_t i=0;i<clips.size();++i) {
        const auto& clip=clips[i];
        if(!clip.included) continue;
        if(clip.end<=clip.start || clip.end>rangeEnd) return {Error::InvalidRange};
        if(clip.start<oldEdge)
        {
            // Do not silently cut another lane's clip crossing the edit edge.
            if(clip.end > oldEdge) return {Error::CrossingClip};
            continue;
        }
        const auto start=clip.start+delta, end=clip.end+delta;
        for(const auto& earlier : clips)
            if(earlier.included && earlier.row == clip.row && earlier.start < oldEdge &&
               earlier.end <= oldEdge && earlier.end > start)
                return {Error::CrossingClip};
        if(clip.locked) return {Error::LockedRow};
        if(clip.linked) return {Error::LinkedClip};
        if(start<0 || end>rangeEnd) return {Error::FilmBoundary};
        if(crosses(clip.start,start) || crosses(clip.end,end)) return {Error::ProtectedMark};
        result.moves.push_back({i,static_cast<std::uint32_t>(start),static_cast<std::uint32_t>(end)});
    }
    return result;
}
}
