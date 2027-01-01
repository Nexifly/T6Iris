#pragma once
#include "Nexifly/Components/SessionDiagnostics.hpp"
#include "GameInterface.hpp"

namespace IWXMVM::Components::SessionDiagnostics
{
    inline Ledger::Ticket CurrentKey(GameInterface& game)
    {
        // Stamp the generation first; a replay boundary during metadata lookup leaves this ticket stale.
        auto key = ledger.Capture({});
        if (game.GetGameState() == Types::GameState::InDemo)
        {
            const auto demo = game.GetDemoInfo();
            key.identity = {std::to_string(static_cast<int>(game.GetGame())),
                            game.GetDvarText("mapname").value_or(""), demo.name, demo.path};
        }
        return key;
    }
}
