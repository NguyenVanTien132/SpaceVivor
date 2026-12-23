#pragma once

#include <string>

// Single-file distribution support. When the executable is built with
// SPACEVIVOR_EMBEDDED_ASSETS, data/ and assets/ live inside it as a resource.
// PrepareEmbeddedWorkingDir() unpacks them to a per-user directory (only when
// the packed content changed) and makes that directory the working directory,
// so every relative "data/", "assets/" and "save/" path keeps working.
//
// Returns true when the working directory is ready. Builds without embedded
// assets return false and the caller falls back to locating the source tree.
bool PrepareEmbeddedWorkingDir();

// Writes a fatal startup error to stderr and shows it in a dialog: the shipped
// executables have no console. Blocks until the player closes the dialog.
void ReportFatalStartupError(const std::string& message);
