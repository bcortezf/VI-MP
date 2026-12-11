-- vimp-trainer, client side: the menu (html/) and what its items do in this game.
--
-- The page sends every choice to the 'action' callback as { id = ..., value = ... }; the answer carries a
-- line for the page to show and the state it draws (toggles, saved places, the world).

local open = false
local rights = { player = true, world = false }
local opts = { god = false, noclip = false, infAmmo = false, vehGod = false }
local lastCar = 0          -- the vehicle the trainer made last (deleted when it makes another)
local busy = false         -- a vehicle is being made
local world = nil          -- the server's world, as GlobalState says it

-- ---- helpers --------------------------------------------------------------------------------------
local function me() return PlayerPedId() end

local function myVehicle()
	local v = GetVehiclePedIsIn(me(), false)
	if v ~= 0 and DoesEntityExist(v) then return v end
	return 0
end

-- What moves when the player moves: the vehicle when driving.
local function mover()
	local v = myVehicle()
	return v ~= 0 and v or me()
end

local function hex(m) return ('0x%016X'):format(m) end

local function notify(text, kind)
	SendNUIMessage({ type = 'toast', text = text, kind = kind or 'info' })
end

-- Places the player saved, kept on this PC: "name|x|y|z" lines.
local function loadPlaces()
	local out = {}
	for line in (GetResourceKvpString('places') or ''):gmatch('[^\n]+') do
		local name, x, y, z = line:match('^(.-)|(%S+)|(%S+)|(%S+)$')
		if name and tonumber(x) then out[#out + 1] = { name = name, x = tonumber(x), y = tonumber(y), z = tonumber(z) } end
	end
	return out
end

local function savePlaces(list)
	local lines = {}
	for _, p in ipairs(list) do
		lines[#lines + 1] = ('%s|%.2f|%.2f|%.2f'):format(p.name:gsub('[|\n]', ' '), p.x, p.y, p.z)
	end
	SetResourceKvp('places', table.concat(lines, '\n'))
end

local function state()
	local cats = {}
	for ci, c in ipairs(Config.Vehicles) do
		local models = {}
		for _, m in ipairs(c.models) do models[#models + 1] = { name = m.name, key = hex(m.model) } end
		cats[ci] = { name = c.name, models = models }
	end
	local names = function(list)
		local r = {}
		for i, it in ipairs(list) do r[i] = it.name end
		return r
	end
	local v = myVehicle()
	return {
		opts = opts,
		rights = rights,
		world = world or false,
		vehicles = cats,
		places = Config.Places,
		myPlaces = loadPlaces(),
		weathers = names(Config.Weathers),
		weatherIds = (function()
			local r = {}
			for i, w in ipairs(Config.Weathers) do r[i] = w.id end
			return r
		end)(),
		loadouts = names(Config.Loadouts),
		inVehicle = v ~= 0,
		vehicleModel = v ~= 0 and hex(GetEntityModel(v)) or false,
		key = Config.Key,
	}
end

-- ---- teleport -------------------------------------------------------------------------------------
local function placeAt(x, y, z)
	SetEntityCoords(mover(), vector3(x, y, z), false, false, false, false, -1.0)
end

-- To x, y on the ground: up high first, then down once the ground there has loaded (up to 5 s).
local function teleportGround(x, y, zHint)
	placeAt(x, y, 800.0)
	local untilT = GetGameTimer() + 5000
	while GetGameTimer() < untilT do
		RequestCollisionAtCoord(vector3(x, y, 800.0))
		local found, z = GetGroundZFor_3dCoord(x, y, 1000.0)
		if found then
			placeAt(x, y, z + 1.0)
			return true
		end
		placeAt(x, y, 800.0)
		Wait(50)
	end
	if zHint and zHint > 1.0 then placeAt(x, y, zHint + 1.0) end
	return false
end

-- ---- vehicles -------------------------------------------------------------------------------------
local function spawnCar(model, label)
	if busy then return false, 'Still making the last one' end
	busy = true
	local ped = me()
	local pos, heading
	local old = lastCar ~= 0 and DoesEntityExist(lastCar) and lastCar or 0
	local current = myVehicle()
	if current ~= 0 and current == old then
		-- In the trainer's last one: the new one takes its place.
		pos, heading = GetEntityCoords(current, false), GetEntityHeading(current)
	else
		-- On foot: 4 m ahead. In another vehicle: 5 m to its right.
		local e = current ~= 0 and current or ped
		local at = GetEntityCoords(e, false)
		heading = GetEntityHeading(e)  -- radians in this build
		if current ~= 0 then
			pos = vector3(at.x + math.cos(heading) * 5.0, at.y + math.sin(heading) * 5.0, at.z)
		else
			pos = vector3(at.x - math.sin(heading) * 4.0, at.y + math.cos(heading) * 4.0, at.z)
		end
	end
	if old ~= 0 then
		DeleteEntity(old)
		lastCar = 0
	end
	local v = CreateVehicle(model, pos.x, pos.y, pos.z, heading, true, false)
	busy = false
	if v == 0 then return false, 'The game would not make ' .. label end
	lastCar = v
	SetPedIntoVehicle(me(), v, -1)
	SetVehicleEngineOn(v, true, true, false)
	return true, label .. ' is yours'
end

local function repairCar(v)
	SetVehicleFixed(v)
	SetVehicleEngineHealth(v, 1000.0)
	SetVehicleBodyHealth(v, 1000.0)
	SetVehiclePetrolTankHealth(v, 1000.0)
	SetVehicleDirtLevel(v, 0.0)
	for t = 0, 7 do SetVehicleTyreFixed(v, t) end
end

-- ---- the world ------------------------------------------------------------------------------------
local appliedWeather = nil
local function applyWorld(force)
	if not world then return end
	local h, m = GetClockHours(), GetClockMinutes()
	local diff = math.abs((h * 60 + m) - (world.hour * 60 + world.minute))
	if diff > 720 then diff = 1440 - diff end
	if force or world.frozen or diff >= 2 then
		SetClockTime(world.hour, world.minute, 0, false)
	end
	PauseClock(world.frozen and true or false, false)
	-- The game's own scripts change the weather now and then: said again every time.
	if world.weather then
		SetWeatherType(world.weather, true, false, true, 0.0, false, false)
		appliedWeather = world.weather
	elseif appliedWeather then
		appliedWeather = nil
		ClearWeatherTypePersist()
		ClearOverrideWeather()
	end
end

AddStateBagChangeHandler('vimpTrainerWorld', 'global', function(_, _, value)
	world = type(value) == 'table' and value or nil
	applyWorld(true)
	if open then SendNUIMessage({ type = 'state', state = state() }) end
end)

CreateThread(function()
	world = type(GlobalState.vimpTrainerWorld) == 'table' and GlobalState.vimpTrainerWorld or nil
	applyWorld(true)
	while true do
		Wait(1000)
		applyWorld(false)
	end
end)

-- ---- held features: set again while on (the game's scripts set them back) ------------------------
CreateThread(function()
	while true do
		Wait(500)
		local p = me()
		if opts.god then
			SetEntityInvincible(p, true)
			SetEntityCanBeDamaged(p, false)
		end
		if opts.infAmmo then SetPedInfiniteAmmoClip(p, true) end
		local v = myVehicle()
		if opts.vehGod and v ~= 0 then
			SetEntityInvincible(v, true)
			SetVehicleCanBeVisiblyDamaged(v, false)
			SetVehicleTyresCanBurst(v, false)
		end
	end
end)

-- Noclip: W and S along the view, Space up, Ctrl down, Shift faster. The keys are read as raw keys (the
-- game still gets them, but the player is frozen in place).
local keys = {}
for name, vk in pairs({ W = 0x57, S = 0x53, SPACE = 0x20, CTRL = 0x11, SHIFT = 0x10 }) do
	RegisterRawKeymap('vimp_trainer_' .. name, function() keys[name] = true end, function() keys[name] = false end, vk)
end

local function setNoclip(on)
	opts.noclip = on
	local e = mover()
	FreezeEntityPosition(e, on)
	SetEntityCollision(e, not on, not on, false)
	if not on then SetEntityInvincible(me(), opts.god) end
end

CreateThread(function()
	while true do
		if opts.noclip then
			local e = mover()
			FreezeEntityPosition(e, true)
			SetEntityCollision(e, false, false, false)
			local p, c = GetEntityCoords(e, false), GetGameplayCamCoord()
			-- The camera looks at the player: camera -> player is the view direction.
			local d = p - c
			local len = #d
			local f = (keys.W and 1 or 0) - (keys.S and 1 or 0)
			local u = (keys.SPACE and 1 or 0) - (keys.CTRL and 1 or 0)
			if len > 0.01 and (f ~= 0 or u ~= 0) then
				local speed = (keys.SHIFT and 60.0 or 15.0) * GetFrameTime()
				d = d / len
				SetEntityCoords(e, p + d * (f * speed) + vector3(0.0, 0.0, u * speed), false, false, false, false, -1.0)
			end
			Wait(0)
		else
			Wait(250)
		end
	end
end)

-- ---- the actions ----------------------------------------------------------------------------------
local actions = {}

actions.heal = function()
	local p = me()
	SetEntityHealth(p, GetEntityMaxHealth(p, false), 0, false, false)
	for i = 0, 5 do  -- the six vitals each ped has (health, stamina...)
		local max = ViGetPedVitalMax(p, i)
		if max and max > 0 then ViSetPedVital(p, max, i) end
	end
	return true, 'Healed'
end
actions.god = function(on)
	opts.god = on and true or false
	if not opts.god then
		SetEntityInvincible(me(), false)
		SetEntityCanBeDamaged(me(), true)
	end
	return true, opts.god and 'God mode on' or 'God mode off'
end
actions.noclip = function(on)
	setNoclip(on and true or false)
	return true, opts.noclip and 'Noclip on: W/S move, Space/Ctrl up and down, Shift faster' or 'Noclip off'
end
actions.wanted = function()
	ClearPlayerWantedLevel(me())
	return true, 'Wanted level cleared'
end

actions.spawn = function(v)
	local c = Config.Vehicles[tonumber(v.cat) or 0]
	local m = c and c.models[tonumber(v.i) or 0]
	if not m then return false, 'No such vehicle' end
	return spawnCar(m.model, m.name)
end
actions.spawnKey = function(text)
	local s = tostring(text or ''):gsub('%s', '')
	local key = s:match('^0[xX](%x+)$')
	local model = key and #key <= 16 and tonumber(key, 16)
	if not model then return false, 'A model key looks like 0xAB8A9425D879B1C4' end
	return spawnCar(model, hex(model))
end
actions.repair = function()
	local v = myVehicle()
	if v == 0 then return false, 'Not in a vehicle' end
	repairCar(v)
	return true, 'Vehicle repaired'
end
actions.flip = function()
	local v = myVehicle()
	if v == 0 then return false, 'Not in a vehicle' end
	local r = GetEntityRotation(v, 2)
	SetEntityRotation(v, vector3(0.0, 0.0, r.z), 2, true)
	return true, 'Back on its wheels'
end
actions.vehGod = function(on)
	opts.vehGod = on and true or false
	local v = myVehicle()
	if v ~= 0 and not opts.vehGod then
		SetEntityInvincible(v, false)
		SetVehicleCanBeVisiblyDamaged(v, true)
		SetVehicleTyresCanBurst(v, true)
	end
	return true, opts.vehGod and 'Vehicle god mode on' or 'Vehicle god mode off'
end
actions.deleteCar = function()
	if lastCar == 0 or not DoesEntityExist(lastCar) then
		lastCar = 0
		return false, 'The trainer has no vehicle out'
	end
	DeleteEntity(lastCar)
	lastCar = 0
	return true, 'Vehicle deleted'
end

actions.waypoint = function()
	if not IsWaypointActive() then return false, 'No waypoint on the map' end
	local w = GetWaypointCoords()
	local ok = teleportGround(w.x, w.y, w.z)
	return true, ok and 'At the waypoint' or 'At the waypoint (the ground did not load: placed at its height)'
end
actions.place = function(i)
	local p = Config.Places[tonumber(i) or 0]
	if not p then return false, 'No such place' end
	if p.indoors and myVehicle() ~= 0 then
		-- A car does not fit through the door: out of it first, then there on foot.
		local ped = me()
		ClearPedTasksImmediately(ped, false, false)
		SetEntityCoords(ped, vector3(p.x, p.y, p.z), false, false, false, false, -1.0)
		return true, p.name .. ' (on foot)'
	end
	placeAt(p.x, p.y, p.z)
	return true, p.name
end
actions.myPlace = function(i)
	local p = loadPlaces()[tonumber(i) or 0]
	if not p then return false, 'No such place' end
	placeAt(p.x, p.y, p.z)
	return true, p.name
end
actions.forgetPlace = function(i)
	local list = loadPlaces()
	local p = table.remove(list, tonumber(i) or 0)
	if not p then return false, 'No such place' end
	savePlaces(list)
	return true, 'Forgot ' .. p.name
end
actions.savePlace = function(name)
	name = tostring(name or ''):gsub('^%s+', ''):gsub('%s+$', '')
	local list = loadPlaces()
	if name == '' then name = 'Place ' .. (#list + 1) end
	local at = GetEntityCoords(me(), false)
	list[#list + 1] = { name = name:sub(1, 40), x = at.x, y = at.y, z = at.z }
	savePlaces(list)
	return true, ('Saved %s (%.1f, %.1f, %.1f)'):format(name, at.x, at.y, at.z)
end
actions.coords = function(text)
	local nums = {}
	for n in tostring(text or ''):gmatch('-?%d+%.?%d*') do nums[#nums + 1] = tonumber(n) end
	if #nums < 2 then return false, 'Type x, y and, if you know it, z' end
	if #nums >= 3 then
		placeAt(nums[1], nums[2], nums[3])
	else
		teleportGround(nums[1], nums[2], nil)
	end
	return true, ('At %.1f, %.1f'):format(nums[1], nums[2])
end

actions.loadout = function(i)
	local l = Config.Loadouts[tonumber(i) or 0]
	if not l then return false, 'No such weapon set' end
	GiveWeaponCollectionToPed(me(), l.id, 'loadout')
	return true, l.name .. ' weapons given'
end
actions.ammo = function()
	RefillAmmoInCurrentPedWeapon(me())
	return true, 'Ammo refilled'
end
actions.infAmmo = function(on)
	opts.infAmmo = on and true or false
	if not opts.infAmmo then SetPedInfiniteAmmoClip(me(), false) end
	return true, opts.infAmmo and 'Infinite ammo on' or 'Infinite ammo off'
end

-- The world goes through the server (it checks vimp.trainer.world and tells everyone).
actions.time = function(v)
	local h, m = math.floor(tonumber(v.hour) or -1), math.floor(tonumber(v.minute) or 0)
	if h < 0 or h > 23 then return false, 'Hours go from 0 to 23' end
	TriggerServerEvent('vimp-trainer:setWorld', { hour = h, minute = m })
	return true, nil
end
actions.freeze = function(on)
	TriggerServerEvent('vimp-trainer:setWorld', { frozen = on and true or false })
	return true, nil
end
actions.weather = function(i)
	local w = Config.Weathers[tonumber(i) or 0]
	if not w then return false, 'No such weather' end
	TriggerServerEvent('vimp-trainer:setWorld', { weather = w.id })
	return true, nil
end
actions.weatherReset = function()
	TriggerServerEvent('vimp-trainer:setWorld', { weather = false })
	return true, nil
end

local worldActions = { time = true, freeze = true, weather = true, weatherReset = true }

RegisterNUICallback('action', function(data, cb)
	local f = type(data) == 'table' and actions[data.id]
	if not f then return cb({ ok = false, text = 'Unknown action' }) end
	if worldActions[data.id] then
		if not rights.world then return cb({ ok = false, text = 'Changing the world needs vimp.trainer.world on this server' }) end
	elseif not rights.player then
		return cb({ ok = false, text = 'This server keeps the trainer for allowed players (vimp.trainer.player)' })
	end
	local ok, text = f(data.value)
	cb({ ok = ok, text = text, state = state() })
end)

-- ---- opening and closing --------------------------------------------------------------------------
local function setOpen(on)
	open = on
	if on then TriggerServerEvent('vimp-trainer:hello') end
	SendNUIMessage({ type = on and 'open' or 'close', state = state() })
	SetNuiFocus(on, on)
end

RegisterNUICallback('close', function(_, cb)
	setOpen(false)
	cb({})
end)

RegisterNetEvent('vimp-trainer:rights', function(r)
	rights = { player = r.player and true or false, world = r.world and true or false }
	if open then SendNUIMessage({ type = 'state', state = state() }) end
end)

RegisterNetEvent('vimp-trainer:notify', function(text, kind)
	if open then notify(text, kind) end
end)

RegisterCommand('trainer', function() setOpen(not open) end, false)
RegisterKeyMapping('trainer', 'Open the VI:MP trainer', 'keyboard', Config.Key)

AddEventHandler('onResourceStop', function(res)
	if res ~= GetCurrentResourceName() then return end
	if opts.noclip then setNoclip(false) end
	if opts.god then actions.god(false) end
end)
