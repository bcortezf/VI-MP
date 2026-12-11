-- native-prompt: one of the game's own prompts, made the RDR2 way; E (INPUT_CONTEXT) uses it.
-- PromptRegisterEnd puts it in VI:MP's prompt group, which makes the game draw it (client/native_prompts.h).

local prompt

local function make()
    prompt = PromptRegisterBegin()
    local slot = PromptSetControlAction(prompt, GetHashKey(GetConvar('prompt_control', 'INPUT_ENTER')))  -- slot 0-3, 4: refused
    local label = tonumber(GetConvar('prompt_label', '0')) or 0
    if label ~= 0 then
        PromptSetText(prompt, label)
    else
        PromptSetText(prompt, CreateVarString(10, 'LITERAL_STRING', GetConvar('prompt_text', 'Examinar')))
    end
    PromptSetStandardMode(prompt, 1)
    local radius = tonumber(GetConvar('prompt_radius', '0')) or 0
    if radius > 0 then
        PromptContextSetPoint(prompt, GetEntityCoords(PlayerPedId()))
        PromptContextSetRadius(prompt, radius)
    end
    PromptRegisterEnd(prompt)
    print(('native-prompt: prompt %d, control slot %d, label 0x%08X, radius %s'):format(prompt, slot, label & 0xFFFFFFFF, radius))
end

CreateThread(function()
    Wait(1000)
    make()
    while true do
        Wait(0)
        if PromptIsJustPressed(prompt) then print('native-prompt: pressed') end
    end
end)

AddEventHandler('onClientResourceStop', function(res)
    if res == GetCurrentResourceName() and prompt then PromptDelete(prompt) end
end)
