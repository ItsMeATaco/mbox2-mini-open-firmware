// Mbox Hub on Linux. RunHub returns the process's exit code.
//
//   mbox-hub                       open the window
//   mbox-hub --tray                start hidden in the tray
//   mbox-hub --snapshot x.png      run for 3 s, save the window's image, exit
//   ... --view levels|loudness|spectrum|phase, --panel open|closed, --delay SECONDS   as on Windows
//   mbox-hub --uninstall           remove the installed hub, after asking
#pragma once

int RunHub(int argc, char** argv);
bool QuitRunningHub();  // asks it to quit, and waits a moment; false if it's still there
