-- "Examine": a prompt at a place, 2 m ahead of where we stand when the resource starts.
CreateThread(function()
    local ped = PlayerPedId()
    while ped == 0 or not DoesEntityExist(ped) do
        Wait(500)
        ped = PlayerPedId()
    end
    local at = GetEntityCoords(ped) + GetEntityForwardVector(ped) * 2.0
    AddInteractionPrompt({
        coords = at,
        key = 'F',
        text = 'Examine',
        distance = 2.0,
        range = 10.0,
        onPress = function(id)
            print(('examined the spot at %.1f, %.1f, %.1f'):format(at.x, at.y, at.z))
            SetInteractionPromptText(id, 'Examine again')
        end,
    })
end)

-- "Wave": a prompt over every other player, made when they come and taken away when they go.
local waves = {} -- server id -> prompt id
CreateThread(function()
    while true do
        local seen = {}
        for _, player in ipairs(GetActivePlayers()) do
            local sid = GetPlayerServerId(player)
            if player ~= PlayerId() and sid ~= 0 then
                seen[sid] = true
                if not waves[sid] then
                    waves[sid] = AddInteractionPrompt({
                        player = sid,
                        offset = vector3(0.0, 0.0, 1.1),
                        key = 'E',
                        text = 'Wave',
                        distance = 3.0,
                        range = 15.0,
                    })
                end
            end
        end
        for sid, id in pairs(waves) do
            if not seen[sid] then
                RemoveInteractionPrompt(id)
                waves[sid] = nil
            end
        end
        Wait(1000)
    end
end)

-- Every press also raises a local event, here for the "Wave" prompts (they have no onPress).
AddEventHandler('vimp:promptPressed', function(id)
    for sid, wave in pairs(waves) do
        if wave == id then
            print(('waved at %s'):format(GetPlayerName(GetPlayerFromServerId(sid)) or sid))
        end
    end
end)
