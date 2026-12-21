#pragma once

#include <filesystem>

namespace devilution {

/**
 * Sets current and maximum durability of every equipped item that has
 * durability to 255 (DevilutionX treats 255 as indestructible).
 *
 * The save is modified in place. Besides the packed "hero" entry, DevilutionX
 * keeps full item records in "heroitems" (loaded over the packed items) and in
 * "game" (the saved game in progress); all present entries are updated so the
 * change survives loading. The saved game is preserved.
 *
 * Returns false (without writing anything) on any error.
 */
bool MaxEquippedDurability(const std::filesystem::path &savePath);

} // namespace devilution
