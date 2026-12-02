#pragma once

#include "parity/backend.h"

namespace noc {

// The whole run of an executable with the engine behind backend: options,
// reading the game, preprocessing, the search of one player (or the race of
// both) and the report. Returns the exit status.
int runNoc(int argc, char* argv[], Backend& backend);

} // namespace noc
