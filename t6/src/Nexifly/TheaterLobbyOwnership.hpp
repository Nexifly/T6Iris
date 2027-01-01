#pragma once

#include <cstdint>
#include <optional>

namespace IWXMVM::T6::TheaterLobbyOwnership
{
    enum class Evidence { ActiveOrReady, TheaterNotReady, OutsideOrUnknown };

    struct Lease
    {
        static constexpr std::uint64_t OutsideGraceMs = 5000;
        static constexpr std::uint64_t TheaterSettleMs = 30000;

        bool Keep(std::uint64_t now, Evidence evidence)
        {
            if (evidence == Evidence::ActiveOrReady)
            {
                uncertainSince.reset();
                outsideSince.reset();
                return true;
            }

            if (!uncertainSince) uncertainSince = now;
            if (now - *uncertainSince >= TheaterSettleMs) return false;

            if (evidence == Evidence::TheaterNotReady)
            {
                outsideSince.reset();
                return true;
            }

            if (!outsideSince) outsideSince = now;
            return now - *outsideSince < OutsideGraceMs;
        }

    private:
        std::optional<std::uint64_t> uncertainSince;
        std::optional<std::uint64_t> outsideSince;
    };
}
