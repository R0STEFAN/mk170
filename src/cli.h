#pragma once

namespace mk170 {

// Returns -1 when the app should launch the GUI normally, otherwise a process exit code.
int maybeRunCli(int argc, char *argv[]);

} // namespace mk170
