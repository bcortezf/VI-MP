-- native-prompt: one of the game's own prompts, made with GTA VI's natives as the game's scripts call them.
-- E (INPUT_ENTER on larp's keyboard) uses it. VI:MP puts it in its prompt group every frame, which makes the
-- game draw it (client/native_prompts.h); the script does nothing for that.

local prompt

local function make()
    prompt = UiPromptRegisterBegin()
    local slot = UiPromptSetControlAction(prompt, GetHashKey(GetConvar('prompt_control', 'INPUT_ENTER')))  -- slot 0-3, 4: refused
    local label = tonumber(GetConvar('prompt_label', '0')) or 0
    if label ~= 0 then
        UiPromptSetText(prompt, label)  -- a game label's hash, as the native takes it
    else
        UiPromptSetText(prompt, GetConvar('prompt_text', 'Examinar'))  -- VI:MP's extension: a text of our own
    end
    UiPromptSetStandardMode(prompt, 1)
    local radius = tonumber(GetConvar('prompt_radius', '0')) or 0
    if radius > 0 then
        UiPromptContextSetPoint(prompt, GetEntityCoords(PlayerPedId()))
        UiPromptContextSetRadius(prompt, radius)
    end
    UiPromptRegisterEnd(prompt)
    print(('native-prompt: prompt %d, control slot %d, label 0x%08X, radius %s'):format(prompt, slot, label & 0xFFFFFFFF, radius))
end

CreateThread(function()
    Wait(1000)
    make()
    while true do
        Wait(0)
        if UiPromptIsJustPressed(prompt) then print('native-prompt: pressed') end
    end
end)

-- VI:MP deletes a stopping resource's prompts itself; deleting it here too is harmless.
AddEventHandler('onClientResourceStop', function(res)
    if res == GetCurrentResourceName() and prompt then UiPromptDelete(prompt) end
end)
