#pragma once

// supd's install and remove commands, as the app types them into CMD Injector
// (Services/Injector) or shows them to type by hand - the same lines both
// ways, run as SYSTEM, so they are built here and pinned by tst_console.
//
// - supd lives outside the package (SCM does not start an image inside one),
//   in kSupdDir; the package carries supd.exe at its root beside the app's
//   own SupCore.dll, sqlite3.dll and cacert.pem (the same files), and the
//   install copies those four out. Not a supd\ folder: VS's Release deploy
//   (MdilXapCompile) flattens the package's folders, so supd\SupCore.dll
//   collided with the root's and the deploy failed (DEP6810, error 1004).
// - stop comes before copy: a running supd holds its files. It stops
//   asynchronously, so copy is tried again (tries), as is the folder's removal.
// - rd leaves ERRORLEVEL 0 on files it could not delete, so removing checks
//   the folder is gone (the if exist / cmd /c exit line, verified on a Lumia 930).
// - The app's data (LocalState\sup: the signed-in account) is never removed:
//   it is the app's, not supd's.
// - The console's code page is unknown: a non-ASCII path gives no script.
//
// Plain C++11, no WinRT. Paths are UTF-8.

#include <string>
#include <vector>

#include "Data/cmdconsole.h"

namespace sup { namespace data {

extern const char kSupdDir[];

// md, md, stop, copy, install, start, status; empty if a path is not ASCII.
std::vector<Command> installScript(const std::string &packageDir, const std::string &dataDir);
// stop, remove, rd + the check that the folder is gone.
std::vector<Command> removeScript();

}} // namespace sup::data
