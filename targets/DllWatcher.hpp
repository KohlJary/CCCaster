#pragma once

#include <cstdint>
#include <string>

// mystic-eyes watcher: read-only, logs both players' state once per game frame to jsonl.
// Enabled only when the folder <appDir><FOLDER>watch\ exists. Never writes game memory.
namespace DllWatcher
{

// Called once per game frame with the inputs the game will see this frame.
// remotePlayer: 1 or 2 when the other side is a human over netplay, else 0. Their inputs are logged
// unless MYSTIC_DROP_OPPONENT_INPUTS=1; the consent rule (model only people who said yes) lives in the analysis.
// rollback: netplay rollback frames; logs then may hold predicted inputs (header says so).
void frame ( uint16_t p1Input, uint16_t p2Input, bool isRerun, uint8_t remotePlayer, uint8_t rollback );

// Close the current log (e.g. leaving in-game, or on shutdown).
void close();

} // namespace DllWatcher
