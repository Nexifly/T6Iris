#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace IWXMVM::UI::ShotReviewLogic
{
    constexpr std::size_t PixelBudget = 24u * 1024u * 1024u;
    constexpr std::size_t FrameCap = 240;
    constexpr std::uint32_t NormalInterval = 80;
    constexpr std::uint32_t SlowInterval = 160;

    struct Range
    {
        std::uint32_t start, end;
        bool Fits(std::uint32_t timelineEnd) const { return start < end && end <= timelineEnd; }
    };

    struct Size
    {
        unsigned cols, rows;
        friend bool operator==(Size, Size) = default;
    };

    struct ReferenceFrame
    {
        std::string film;
        int uiFrame;
        std::uint32_t reset, drawnTick, sourceTick;
        Size backBuffer;
        friend bool operator==(const ReferenceFrame&, const ReferenceFrame&) = default;
    };

    inline bool SameResolvedReplay(std::string_view storedPath, std::string_view livePath)
    {
        return !storedPath.empty() && storedPath == livePath;
    }

    inline bool MayCaptureReference(const ReferenceFrame& requested, const std::optional<ReferenceFrame>& live)
    {
        return live && SameResolvedReplay(requested.film, live->film) &&
               requested.backBuffer.cols && requested.backBuffer.rows &&
               requested == *live;
    }

    enum class ViewSource { Unavailable, FullFrame, Stream, ReturningFromStream };

    struct ViewStamp
    {
        int uiFrame = -1;
        ViewSource source = ViewSource::Unavailable;
        bool wasStream = false;

        void Observe(int frame, bool ready, bool stream)
        {
            if (stream)
            {
                source = ViewSource::Stream;
                wasStream = true;
            }
            else if (!ready)
                source = ViewSource::Unavailable;
            else if (wasStream || (uiFrame == frame && source == ViewSource::ReturningFromStream))
            {
                // Don't trust the first otherwise eligible frame after a studio stream preview.
                source = ViewSource::ReturningFromStream;
                wasStream = false;
            }
            else
                source = ViewSource::FullFrame;
            uiFrame = frame;
        }

        ViewSource Current(int frame, bool streamSelected) const
        {
            // Capture's Streams controls run after Game View. Lock out both a frame drawn with
            // the old stream still visible and a stream activated after a full frame drew.
            if (streamSelected) return ViewSource::Stream;
            return frame == uiFrame ? source : ViewSource::Unavailable;
        }
    };

    inline Size FitSize(unsigned width, unsigned height, unsigned maxWidth, unsigned maxHeight)
    {
        if (!width || !height || !maxWidth || !maxHeight) return {};
        const auto cols = std::min(width, maxWidth);
        const auto rows = std::min(height, maxHeight);
        if (std::uint64_t(cols) * height <= std::uint64_t(rows) * width)
            return {cols, std::max(1u, static_cast<unsigned>(std::uint64_t(cols) * height / width))};
        return {std::max(1u, static_cast<unsigned>(std::uint64_t(rows) * width / height)), rows};
    }

    inline std::size_t Capacity(Size size)
    {
        if (!size.cols || !size.rows) return 0;
        // Divide first to keep this safe even if called with bad dimensions.
        return std::min(FrameCap, PixelBudget / 4 / size.cols / size.rows);
    }

    inline Size PreviewSize(Size source, std::optional<Range> range, bool adaptive)
    {
        constexpr unsigned largest = 512, smallest = 192;
        const auto fit = [&](unsigned width) { return FitSize(source.cols, source.rows, width, width * 3 / 4); };
        const auto full = fit(largest);
        if (!adaptive || !range || range->end <= range->start || !full.cols || !full.rows)
            return full;

        // Choose the largest stable proxy with space for a normal-cadence preview, including In and Out.
        // For long ranges beyond FrameCap, FitInterval spreads the samples; it does not evict the start.
        const auto span = std::uint64_t(range->end) - range->start;
        const auto ideal = std::min<std::uint64_t>(FrameCap, (span + NormalInterval - 1) / NormalInterval + 1);
        if (Capacity(full) >= ideal) return full;
        if (Capacity(fit(smallest)) < ideal) return fit(smallest);
        unsigned lo = smallest, hi = largest - 1;
        while (lo < hi)
        {
            const auto mid = lo + (hi - lo + 1) / 2;
            if (Capacity(fit(mid)) >= ideal) lo = mid;
            else hi = mid - 1;
        }
        return fit(lo);
    }

    inline std::uint32_t FitInterval(std::optional<Range> range, std::size_t capacity,
                                     std::uint32_t interval)
    {
        if (!range || range->end <= range->start || capacity < 2) return interval;
        const auto slots = capacity - 1;
        const auto span = std::uint64_t(range->end) - range->start;
        return std::max(interval, static_cast<std::uint32_t>(span / slots + (span % slots != 0)));
    }

    enum class Action { Wait, Sample, Complete, Rewound };

    inline Action Next(std::uint32_t tick, std::optional<std::uint32_t> last, std::uint32_t interval,
                       std::optional<Range> range)
    {
        if (last && tick < *last) return Action::Rewound;
        if (range && tick > range->end) return Action::Complete;
        if (range && tick < range->start) return Action::Wait;
        // Out is an explicit editor boundary. Cadence applies to interior samples, not Out.
        if (range && tick == range->end)
            return last && *last == tick ? Action::Complete : Action::Sample;
        if (last && (tick == *last || tick - *last < interval)) return Action::Wait;
        return Action::Sample;
    }

    // The first accepted sample fixes the proxy size. During the run, adapt cadence only and require
    // repeated evidence so a single slow staging copy does not hurt the entire preview.
    struct Cadence
    {
        bool slow = false;
        unsigned expensive = 0, cheap = 0;

        void Observe(double milliseconds)
        {
            if (!slow)
            {
                expensive = milliseconds > 12.0 ? expensive + 1 : 0;
                if (expensive >= 3) { slow = true; expensive = 0; }
            }
            else
            {
                cheap = milliseconds < 5.0 ? cheap + 1 : 0;
                if (cheap >= 6) { slow = false; cheap = 0; }
            }
        }

        std::uint32_t Interval() const { return slow ? SlowInterval : NormalInterval; }
    };
}
