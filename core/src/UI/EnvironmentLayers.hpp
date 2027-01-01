#pragma once

namespace IWXMVM::UI
{
    // Evaluate the current film's weather and light adjustments before those passes draw.
    void ApplyEnvironmentAtPlayhead();
    bool IsStockLookComparisonActive();
}
