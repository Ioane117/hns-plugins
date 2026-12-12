#pragma once
#include "common.h"

class HNSPlayer;

// Per-player field of view: !fov <value> in chat (or hns_fov_set <value> in the player's console).
//
// The server sets the player controller's m_iDesiredFOV, the same field CS2KZ's FOV option and CounterStrikeSharp FOV
// plugins write. It changes only that player's view; scoped weapons still zoom from it. Each choice is saved by SteamID64
// in cfg/hns-movement/player-fov.txt, so it comes back on reconnect and map change. Players who never chose are left alone.
// The value is checked every frame and put back if anything (a respawn, a team change) resets it.
namespace hns::fov
{
	// Read cfg/hns-movement/player-fov.txt. Called from hns::config::Load.
	void Load();
	void OnGameFrame();
	void OnPlayerReset(HNSPlayer *player);
	// Chat !fov / console hns_fov_set. args is the text after the command word (may be empty).
	void Command(CPlayerSlot slot, const char *args);
} // namespace hns::fov
