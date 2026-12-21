#include "durability.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>

#include "codec.h"
#include "mpq/mpq_reader.hpp"
#include "mpq/mpq_writer.hpp"
#include "pack.h"
#include "pfile.h"

namespace devilution {

namespace {

// Layout of a serialized Item as written by DevilutionX's SaveItem().
constexpr size_t ItemRecordSize = 368;
constexpr size_t ItemSeedOffset = 0;
constexpr size_t ItemDurabilityOffset = 236;
constexpr size_t ItemMaxDurabilityOffset = 240;
// "heroitems" starts with a one-byte Hellfire flag, followed by InvBody.
constexpr size_t HeroItemsBodyOffset = 1;

constexpr uint8_t MaxDurability = 255;

struct Entry {
	std::unique_ptr<std::byte[]> data;
	size_t size = 0;
};

int32_t ReadLE32(const std::byte *p)
{
	int32_t v;
	std::memcpy(&v, p, sizeof(v));
	return v;
}

void WriteLE32(std::byte *p, int32_t v)
{
	std::memcpy(p, &v, sizeof(v));
}

std::optional<Entry> ReadEntry(MpqArchive &archive, const char *name)
{
	Entry e;
	e.data = ReadArchive(archive, name, &e.size);
	if (e.data == nullptr)
		return std::nullopt;
	return e;
}

bool IsEquipped(const ItemPack &item)
{
	return item.idx != 0xFFFF;
}

/** Checks that the InvBody records starting at `base` match the packed hero's equipped items. */
bool BodyMatches(const Entry &e, size_t base, const PlayerPack &pack)
{
	if (base + NUM_INVLOC * ItemRecordSize > e.size)
		return false;
	bool any = false;
	for (int k = 0; k < NUM_INVLOC; ++k) {
		const ItemPack &ip = pack.InvBody[k];
		if (!IsEquipped(ip))
			continue;
		const std::byte *rec = e.data.get() + base + k * ItemRecordSize;
		if (static_cast<uint32_t>(ReadLE32(rec + ItemSeedOffset)) != ip.iSeed
		    || ReadLE32(rec + ItemMaxDurabilityOffset) != ip.bMDur)
			return false;
		any = true;
	}
	return any;
}

/** The game file has no fixed offset for the player's items, so search for them. */
std::optional<size_t> FindBodyInGame(const Entry &game, const PlayerPack &pack)
{
	for (size_t o = 0; o + NUM_INVLOC * ItemRecordSize <= game.size; ++o) {
		if (BodyMatches(game, o, pack))
			return o;
	}
	return std::nullopt;
}

void SetRecordDurability(Entry &e, size_t base, int slot)
{
	std::byte *rec = e.data.get() + base + slot * ItemRecordSize;
	WriteLE32(rec + ItemDurabilityOffset, MaxDurability);
	WriteLE32(rec + ItemMaxDurabilityOffset, MaxDurability);
}

bool WriteEntry(MpqWriter &writer, const char *name, const Entry &e)
{
	const size_t len = codec_get_encoded_len(e.size);
	std::unique_ptr<std::byte[]> buf(new std::byte[len]);
	std::memcpy(buf.get(), e.data.get(), e.size);
	codec_encode(buf.get(), e.size, len, pfile_get_password());
	return writer.WriteFile(name, buf.get(), len);
}

} // namespace

bool MaxEquippedDurability(const std::filesystem::path &savePath)
{
	std::optional<Entry> hero, heroItems, game;
	{
		int32_t error;
		auto archive = MpqArchive::Open(savePath.string().c_str(), error);
		if (!archive) {
			std::cerr << "Unable to open save archive: " << MpqArchive::ErrorMessage(error) << "\n";
			return false;
		}
		hero = ReadEntry(*archive, "hero");
		heroItems = ReadEntry(*archive, "heroitems"); // absent in older saves
		game = ReadEntry(*archive, "game");           // absent in multiplayer saves
	} // close the reader before writing

	if (!hero || hero->size != sizeof(PlayerPack)) {
		std::cerr << "Invalid hero data\n";
		return false;
	}
	PlayerPack pack;
	std::memcpy(&pack, hero->data.get(), sizeof(pack));

	if (heroItems && !BodyMatches(*heroItems, HeroItemsBodyOffset, pack)) {
		std::cerr << "heroitems does not match hero; refusing to modify save\n";
		return false;
	}
	std::optional<size_t> gameBase;
	if (game) {
		gameBase = FindBodyInGame(*game, pack);
		if (!gameBase) {
			std::cerr << "Could not locate equipped items in game; refusing to modify save\n";
			return false;
		}
	}

	int changed = 0;
	for (int k = 0; k < NUM_INVLOC; ++k) {
		ItemPack &ip = pack.InvBody[k];
		if (!IsEquipped(ip) || ip.bMDur == 0)
			continue; // empty slot, or item without durability (rings, amulets)
		std::cout << "slot " << k << ": " << int(ip.bDur) << "/" << int(ip.bMDur)
		          << " -> " << int(MaxDurability) << "/" << int(MaxDurability) << "\n";
		ip.bDur = MaxDurability;
		ip.bMDur = MaxDurability;
		if (heroItems)
			SetRecordDurability(*heroItems, HeroItemsBodyOffset, k);
		if (gameBase)
			SetRecordDurability(*game, *gameBase, k);
		++changed;
	}
	if (changed == 0) {
		std::cout << "No equipped items with durability\n";
		return true;
	}
	std::memcpy(hero->data.get(), &pack, sizeof(pack));

	MpqWriter writer(savePath.string().c_str());
	if (!WriteEntry(writer, "hero", *hero)
	    || (heroItems && !WriteEntry(writer, "heroitems", *heroItems))
	    || (game && !WriteEntry(writer, "game", *game))) {
		std::cerr << "Failed to write save archive\n";
		return false;
	}
	return true;
}

} // namespace devilution
