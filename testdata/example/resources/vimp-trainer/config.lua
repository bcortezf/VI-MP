-- vimp-trainer's data, read by the client and the server. Edit it to add vehicles and places; `restart
-- vimp-trainer` in the server window sends the new version to everyone.
Config = {}

-- The key that opens and closes the menu, by FiveM's key names (RegisterKeyMapping). F1 is free in VI:MP and
-- larp: F2, F3, F4, F5 to F11, Enter, T and the game's own keys are taken.
Config.Key = 'F1'

-- Vehicles by category. GTA VI names models by 64-bit keys, not by GTA V names: a car's key shows in
-- the trainer ("Vehicles > Current vehicle's model") or in ViceHook's console (GET_ENTITY_MODEL).
Config.Vehicles = {
	{
		name = 'Tested in VI:MP',
		models = {
			{ name = 'Car A', model = 0xAB8A9425D879B1C4 },
			{ name = 'Car B', model = 0xC90B5928E300DA7F },
			{ name = 'Car C', model = 0x6CA96923A869BA29 },
			{ name = 'Car D', model = 0xC6046E50D9AAB079 },
		},
	},
}

-- Places for everyone. Each player can save their own in the menu as well (kept on their PC).
Config.Places = {
	{ name = 'Default spawn', x = -2283.9, y = -5936.5, z = 2.9 },
	-- indoors: the player arrives on foot; a vehicle stays where it was.
	{ name = "Jason's house", x = -2349.9, y = -5530.5, z = 7.0, indoors = true },
}

-- Weather types, by the game's own names.
Config.Weathers = {
	{ name = 'Sunny', id = 'sunny' },
	{ name = 'Clear', id = 'am_clear' },
	{ name = 'High pressure', id = 'highpressure' },
	{ name = 'Mixed clouds', id = 'am_mixed' },
	{ name = 'Fog', id = 'fog' },
	{ name = 'Heavy fog', id = 'am_fog' },
	{ name = 'Heavy rain', id = 'am_heavyrain' },
	{ name = 'Thunderstorm', id = 'am_thunder_storm' },
	{ name = 'Lightning', id = 'am_thunder_lightning_au' },
	{ name = 'Tropical storm', id = 'am_tropical_storm' },
	{ name = 'Hurricane', id = 'hurricane' },
}

-- Weapon sets: the game's cheat loadouts (GTA VI has no GIVE_WEAPON_TO_PED with GTA V's weapon names).
Config.Loadouts = {
	{ name = 'Basic', id = 'LOADOUT_CHEAT_BASIC_WEAPONS' },
	{ name = 'Gunslinger', id = 'LOADOUT_CHEAT_GUNSLINGER_WEAPONS' },
	{ name = 'Heavy', id = 'LOADOUT_CHEAT_HEAVY_WEAPONS' },
	{ name = 'Stealth', id = 'LOADOUT_CHEAT_STEALTH_WEAPONS' },
}
