-- sessionmanager: VI:MP's server hosts the session itself. This one keeps a list scripts can read
-- (exports.sessionmanager:getSession(), GlobalState.sessionPlayers) and answers FiveM's old hostingSession events,
-- so that a resource that sends them does not wait for ever. `session` in the server window lists it.
--
-- Taken from vimp (gecko-vimp), https://github.com/Geckomacabre/vimp, commit c4a47fe,
-- resources/[system]/sessionmanager/server.lua. Copyright (c) the vimp contributors, GPL-3.0-or-later.
-- Changed for VI:MP: the list is also filled with who is already in when the resource (re)starts, and the export
-- gives a copy.

local session = {}   -- server id -> { name, since }

local function publish()
    local n = 0
    for _ in pairs(session) do n = n + 1 end
    GlobalState.sessionPlayers = n
end

local function add(id)
    session[id] = { name = GetPlayerName(id), since = GetGameTimer() }
    publish()
end

for _, id in ipairs(GetPlayers()) do session[tonumber(id)] = { name = GetPlayerName(id), since = GetGameTimer() } end
publish()

AddEventHandler('playerJoining', function()
    add(source)
end)

AddEventHandler('playerDropped', function()
    session[source] = nil
    publish()
end)

RegisterNetEvent('hostingSession', function()
    TriggerClientEvent('sessionHostResult', source, 'free')
end)
RegisterNetEvent('hostedSession', function() end)

exports('getSession', function()
    local copy = {}
    for id, p in pairs(session) do copy[id] = { name = p.name, since = p.since } end
    return copy
end)

RegisterCommand('session', function(src)
    if src ~= 0 then return end
    for id, p in pairs(session) do
        print(('[%d] %s, %d s'):format(id, p.name or '?', (GetGameTimer() - p.since) // 1000))
    end
end, true)
