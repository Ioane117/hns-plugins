#include "hns_fov.h"
#include "hns_config.h"
#include "hns_player.h"
#include "utils/utils.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

#include "tier0/memdbgon.h"

using hns::config::settings;

#define HNS_FOV_PATH "cfg/hns-movement/player-fov.txt"

namespace hns::fov
{
	// CS2's own default, used for "!fov reset" and when the feature is switched off.
	static constexpr i32 DEFAULT_FOV = 90;

	struct State
	{
		u64 steamID {}; // SteamID64 the wanted value was looked up for (0 = not looked up yet)
		i32 wanted {};  // 0 = the player never chose, leave their FOV alone
		bool applied {}; // the plugin has written m_iDesiredFOV for this player
	};

	static State states[MAX_PLAYERS + 1];
	static std::unordered_map<u64, i32> saved;

	static_function State *GetState(i32 slot)
	{
		return (slot >= 0 && slot <= MAX_PLAYERS) ? &states[slot] : nullptr;
	}

	static_function i32 Clamp(i32 value)
	{
		i32 lo = settings.fovMin;
		i32 hi = settings.fovMax < lo ? lo : settings.fovMax;
		return value < lo ? lo : (value > hi ? hi : value);
	}

	static_function void AbsPath(char *out, size_t size, const char *relative)
	{
		V_snprintf(out, size, "%s/csgo/%s", Plat_GetGameDirectory(), relative);
	}

	void Load()
	{
		saved.clear();
		char path[512];
		AbsPath(path, sizeof(path), HNS_FOV_PATH);
		FILE *fp = fopen(path, "rb");
		if (!fp)
		{
			return; // nobody has chosen a FOV yet
		}
		char line[128];
		while (fgets(line, sizeof(line), fp))
		{
			if (line[0] == '/' || line[0] == '#')
			{
				continue;
			}
			char *end = nullptr;
			unsigned long long steamID = strtoull(line, &end, 10);
			if (!end || end == line || steamID == 0)
			{
				continue;
			}
			long value = strtol(end, nullptr, 10);
			if (value > 0)
			{
				saved[(u64)steamID] = (i32)value;
			}
		}
		fclose(fp);
		// Look everyone up again with the fresh values.
		for (State &state : states)
		{
			state.steamID = 0;
		}
	}

	// Write the whole file to a temp file and rename it over the old one, so a crash mid-write never loses the list.
	static_function void Save()
	{
		char path[512];
		char tmpPath[520];
		AbsPath(path, sizeof(path), HNS_FOV_PATH);
		V_snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);
		FILE *fp = fopen(tmpPath, "wb");
		if (!fp)
		{
			META_CONPRINTF("[hns-movement] Could not write %s\n", tmpPath);
			return;
		}
		fprintf(fp, "// Field of view each player picked with !fov. Written by hns-movement: <SteamID64> <fov>\n");
		for (const auto &[steamID, value] : saved)
		{
			fprintf(fp, "%llu %i\n", (unsigned long long)steamID, value);
		}
		fclose(fp);
		if (rename(tmpPath, path) != 0)
		{
			META_CONPRINTF("[hns-movement] Could not replace %s\n", path);
		}
	}

	static_function u64 SteamIDOf(HNSPlayer *player)
	{
		// The unvalidated ID is known from connect, so the FOV is right from the first spawn.
		return player->GetSteamId64(false);
	}

	static_function void Write(CCSPlayerController *controller, i32 value)
	{
		if ((i32)controller->m_iDesiredFOV() == value)
		{
			return;
		}
		uint32 fov = (uint32)value;
		controller->m_iDesiredFOV(fov);
	}

	void OnGameFrame()
	{
		for (i32 i = 0; i < MAX_PLAYERS; i++)
		{
			State &state = states[i];
			HNSPlayer *player = g_pHNSPlayerManager->ToPlayer(CPlayerSlot(i));
			if (!player || !player->IsConnectedController() || player->IsFakeClient())
			{
				continue;
			}
			CCSPlayerController *controller = player->GetController();
			if (!settings.fov)
			{
				// Switched off with hns_fov 0: hand back CS2's default once, then leave the player alone.
				if (state.applied)
				{
					Write(controller, DEFAULT_FOV);
					state.applied = false;
				}
				continue;
			}
			u64 steamID = SteamIDOf(player);
			if (steamID != 0 && steamID != state.steamID)
			{
				state.steamID = steamID;
				auto it = saved.find(steamID);
				state.wanted = it != saved.end() ? Clamp(it->second) : 0;
			}
			if (state.wanted > 0)
			{
				Write(controller, state.wanted);
				state.applied = true;
			}
		}
	}

	void OnPlayerReset(HNSPlayer *player)
	{
		if (State *state = GetState(player ? player->GetPlayerSlot().Get() : -1))
		{
			*state = {};
		}
	}

	void Command(CPlayerSlot slot, const char *args)
	{
		HNSPlayer *player = g_pHNSPlayerManager->ToPlayer(slot);
		State *state = GetState(slot.Get());
		if (!player || !state || !player->GetController())
		{
			return;
		}
		CCSPlayerController *controller = player->GetController();
		if (!settings.fov)
		{
			utils::CPrintChat(controller, " {grey}FOV changing is switched off on this server.");
			return;
		}
		while (args && *args == ' ')
		{
			args++;
		}
		if (!args || !*args)
		{
			utils::CPrintChat(controller, " {grey}Your FOV is {default}%u{grey}. Type {default}!fov <%i-%i>{grey} to change it, or {default}!fov reset{grey}.",
							  controller->m_iDesiredFOV(), settings.fovMin, settings.fovMax);
			return;
		}
		u64 steamID = SteamIDOf(player);
		if (V_strnicmp(args, "reset", 5) == 0 || V_strnicmp(args, "default", 7) == 0)
		{
			if (steamID != 0 && saved.erase(steamID) > 0)
			{
				Save();
			}
			state->steamID = steamID;
			state->wanted = 0;
			Write(controller, DEFAULT_FOV);
			state->applied = false;
			utils::CPrintChat(controller, " {grey}FOV reset to {default}%i{grey}.", DEFAULT_FOV);
			return;
		}
		if (!isdigit((unsigned char)args[0]))
		{
			utils::CPrintChat(controller, " {grey}Usage: {default}!fov <%i-%i>{grey} or {default}!fov reset{grey}.", settings.fovMin, settings.fovMax);
			return;
		}
		i32 requested = atoi(args);
		i32 value = Clamp(requested);
		state->steamID = steamID;
		state->wanted = value;
		Write(controller, value);
		state->applied = true;
		if (steamID != 0)
		{
			saved[steamID] = value;
			Save();
		}
		if (value != requested)
		{
			utils::CPrintChat(controller, " {grey}FOV set to {default}%i{grey} (allowed %i-%i).", value, settings.fovMin, settings.fovMax);
		}
		else
		{
			utils::CPrintChat(controller, " {grey}FOV set to {default}%i{grey}.", value);
		}
	}
} // namespace hns::fov

CON_COMMAND_F(hns_fov_set, "Set your field of view: hns_fov_set <value> | reset", FCVAR_CLIENT_CAN_EXECUTE)
{
	CPlayerSlot slot = context.GetPlayerSlot();
	if (slot.Get() < 0)
	{
		META_CONPRINTF("hns_fov_set is a player command (!fov in chat). hns_fov 0 in hns-movement.cfg switches it off.\n");
		return;
	}
	hns::fov::Command(slot, args.ArgC() > 1 ? args.ArgS() : "");
}
