#pragma once

#include <cstdint>
#include <string>

// mystic-eyes watcher: read-only, logs both players' state once per game frame to jsonl.
// Enabled only when the folder <appDir><FOLDER>watch\ exists. Never writes game memory.
namespace DllWatcher
{

// Called once per confirmed game frame with the inputs the game will see this frame.
void frame ( uint16_t p1Input, uint16_t p2Input, bool isRerun );

// Close the current log (e.g. leaving in-game, or on shutdown).
void close();

} // namespace DllWatcher
