// Headless CLI and system-theme watcher daemon for linux-keyboards.
// Runs under QCoreApplication (no X11/Wayland display server required).
#pragma once

namespace g70 {

// Returns true if argv requests a CLI subcommand rather than launching the GUI.
bool isCliInvocation(int argc, char **argv);

// Execute the CLI command and return a process exit code.
int runCli(int argc, char **argv);

}  // namespace g70
