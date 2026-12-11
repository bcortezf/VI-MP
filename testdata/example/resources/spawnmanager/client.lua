-- spawnmanager: spawn points, spawnPlayer and auto-respawn after death, with the exports of FiveM's resource, so
-- that a gamemode written for it can call them. It does nothing on its own: VI:MP places freeroam players itself
-- (vimp_spawn), and with no spawn point added a player stays where the game put them.
--
-- Taken from vimp (gecko-vimp), https://github.com/Geckomacabre/vimp, commit c4a47fe,
-- resources/[system]/spawnmanager/spawnmanager.lua. Copyright (c) the vimp contributors, GPL-3.0-or-later.
-- Changed for VI:MP: the natives by VI:MP's names, the ground at the spawn point is asked for before the player is
-- moved there, and spawnPlayer sets the heading. The model of a spawn point is not applied.

local spawnPoints = {}
local nextId = 1
local autoSpawn = false
local autoSpawnCallback = nil
local spawned = false

local function addSpawnPoint(sp)
    if type(sp) ~= 'table' or not tonumber(sp.x) or not tonumber(sp.y) or not tonumber(sp.z) then
        error('addSpawnPoint: needs x, y and z')
    end
    local id = nextId
    nextId = nextId + 1
    spawnPoints[#spawnPoints + 1] = {
        idx = id,
        x = sp.x + 0.0, y = sp.y + 0.0, z = sp.z + 0.0,
        heading = (sp.heading or 0) + 0.0,
        model = sp.model,
    }
    return id
end

local function removeSpawnPoint(id)
    for i = #spawnPoints, 1, -1 do
        if spawnPoints[i].idx == id then table.remove(spawnPoints, i) end
    end
end

local function loadSpawns(text)
    local data = json.decode(text)
    if type(data) ~= 'table' or type(data.spawns) ~= 'table' then error('loadSpawns: expected {"spawns": [...]}') end
    for _, sp in ipairs(data.spawns) do addSpawnPoint(sp) end
end

local function pickSpawn(index)
    if type(index) == 'table' then return index end
    if #spawnPoints == 0 then return nil end
    for _, sp in ipairs(spawnPoints) do
        if sp.idx == index then return sp end
    end
    return spawnPoints[math.random(1, #spawnPoints)]
end

-- spawnPlayer(spawn index or spawn table, callback(spawn))
local function spawnPlayer(spawnIdx, cb)
    local ped = PlayerPedId()
    local sp = pickSpawn(spawnIdx)
    if sp then
        RequestCollisionAtCoord(sp.x + 0.0, sp.y + 0.0, sp.z + 0.0)
        SetEntityCoords(ped, sp.x + 0.0, sp.y + 0.0, sp.z + 0.0)
        SetEntityHeading(ped, (sp.heading or 0.0) + 0.0)
    else
        local c = GetEntityCoords(ped)
        sp = { x = c.x, y = c.y, z = c.z, heading = GetEntityHeading(ped) }
    end
    spawned = true
    TriggerEvent('playerSpawned', sp)
    if cb then cb(sp) end
end

exports('addSpawnPoint', addSpawnPoint)
exports('removeSpawnPoint', removeSpawnPoint)
exports('loadSpawns', loadSpawns)
exports('spawnPlayer', spawnPlayer)
exports('setAutoSpawn', function(on) autoSpawn = on and true or false end)
exports('setAutoSpawnCallback', function(cb) autoSpawnCallback = cb end)
exports('forceRespawn', function() spawned = false end)
exports('getSpawnPoints', function() return spawnPoints end)

CreateThread(function()
    local deadSince = nil
    while true do
        Wait(250)
        if autoSpawn then
            local ped = PlayerPedId()
            if not spawned then
                spawned = true
                if autoSpawnCallback then autoSpawnCallback() else spawnPlayer() end
            elseif ped ~= 0 and IsEntityDead(ped) then
                deadSince = deadSince or GetGameTimer()
                -- The game brings the player back itself; we move them to a spawn point after.
                if GetGameTimer() - deadSince > 2000 then
                    deadSince = nil
                    spawned = false
                end
            else
                deadSince = nil
            end
        end
    end
end)
