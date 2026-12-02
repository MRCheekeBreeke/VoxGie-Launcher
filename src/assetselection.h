#pragma once
#include "releases.h"
// Applies to the game's Windows x64 binary release only, never source archives.
// An empty digest means GitHub did not supply one; callers must disclose that.
bool selectWindowsAsset(const Release &release, Asset *asset, QString *error);
