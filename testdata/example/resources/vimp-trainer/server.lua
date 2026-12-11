-- vimp-trainer, server side: the world everyone shares (time and weather), and who may change it.
--
-- Changing the world needs the ACE right vimp.trainer.world, for example in server.cfg:
--   add_ace group.admin vimp.trainer.world allow
--   add_principal identifier.license:<hash> group.admin
-- Player actions (vehicles, teleport, health, weapons) are free unless `setr vimp_trainer_ace 1`: then they
-- need vimp.trainer.player.
--
-- The world is kept in GlobalState.vimpTrainerWorld, which every player gets (also those who join later):
--   { hour, minute, frozen, weather }  (weather nil: the game's own)
-- While not frozen the server moves the clock on, one game minute every vimp_trainer_minute_ms (2000 ms, as
-- GTA's clock runs), and says the time again every 10 s so that every game agrees.

local MINUTE_MS = GetConvarInt('vimp_trainer_minute_ms', 2000)

local weathers = {}
for _, w in ipairs(Config.Weathers) do weathers[w.id] = true end

local function load()
	local w = GlobalState.vimpTrainerWorld
	if type(w) == 'table' and tonumber(w.hour) then
		return { hour = w.hour, minute = w.minute or 0, frozen = w.frozen and true or false, weather = w.weather }
	end
	return nil  -- nobody set the world yet: every game keeps its own until someone does
end

local world = load()

local function publish()
	GlobalState:set('vimpTrainerWorld', world, true)
end

local function playerAllowed(src)
	if GetConvar('vimp_trainer_ace', '0') ~= '1' then return true end
	return IsPlayerAceAllowed(src, 'vimp.trainer.player')
end

local function worldAllowed(src)
	return IsPlayerAceAllowed(src, 'vimp.trainer.world')
end

-- What a player may do, asked when the menu opens.
RegisterNetEvent('vimp-trainer:hello', function()
	local src = source
	TriggerClientEvent('vimp-trainer:rights', src, { player = playerAllowed(src), world = worldAllowed(src) })
end)

-- A change to the world: { hour = 0..23, minute = 0..59 } and/or { frozen = bool } and/or
-- { weather = id | false }. Checked, kept and sent to everyone.
RegisterNetEvent('vimp-trainer:setWorld', function(change)
	local src = source
	if not worldAllowed(src) then
		TriggerClientEvent('vimp-trainer:notify', src, 'You may not change the world here (vimp.trainer.world).', 'error')
		return
	end
	if type(change) ~= 'table' then return end
	world = world or { hour = 12, minute = 0, frozen = false }
	local what = {}
	if change.hour ~= nil then
		local h = math.floor(tonumber(change.hour) or -1)
		local m = math.floor(tonumber(change.minute) or 0)
		if h < 0 or h > 23 or m < 0 or m > 59 then return end
		world.hour, world.minute = h, m
		what[#what + 1] = ('time %02d:%02d'):format(h, m)
	end
	if change.frozen ~= nil then
		world.frozen = change.frozen and true or false
		what[#what + 1] = world.frozen and 'time frozen' or 'time running'
	end
	if change.weather ~= nil then
		if change.weather == false then
			world.weather = nil
			what[#what + 1] = "the game's own weather"
		elseif weathers[change.weather] then
			world.weather = change.weather
			what[#what + 1] = 'weather ' .. change.weather
		else
			return
		end
	end
	if #what == 0 then return end
	publish()
	local line = ('%s set %s'):format(GetPlayerName(src) or ('player ' .. src), table.concat(what, ', '))
	print(line)
	TriggerClientEvent('vimp-trainer:notify', -1, line, 'world')
end)

-- The clock, while it runs; and the time said again now and then.
CreateThread(function()
	local sinceSaid = 0
	while true do
		Wait(MINUTE_MS)
		if world and not world.frozen then
			world.minute = world.minute + 1
			if world.minute >= 60 then
				world.minute = 0
				world.hour = (world.hour + 1) % 24
			end
			sinceSaid = sinceSaid + MINUTE_MS
			if sinceSaid >= 10000 then
				sinceSaid = 0
				publish()
			end
		end
	end
end)
