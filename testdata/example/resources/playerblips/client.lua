-- playerblips: a minimap blip on every other player whose copy is here.
--
-- Taken from vimp (gecko-vimp), https://github.com/Geckomacabre/vimp, commit c4a47fe,
-- resources/[gameplay]/playerblips/client.lua. Copyright (c) the vimp contributors, GPL-3.0-or-later.
-- Changed for VI:MP: the natives by VI:MP's names; REMOVE_BLIP's pointer is a buffer of our own (VI:MP has no
-- Citizen.PointerValueIntInitialized); a blip also goes when its ped is gone; the /blips command is left out
-- (a client command cannot be typed in VI:MP's chat yet); nothing added while the client does it itself
-- (vimp_client_player_blips).
--
-- The blip is the game's own companion blip, attached to the player's ped, so it follows them by itself. A copy
-- made again (death, model change, coming back in range) is another ped and gets a new blip. A player has no
-- copy while out of range (vimp_range, 300 m by default), so no blip then.

local STYLE_BUDDY = 0x811F9939    -- joaat "blip_style_buddy"
local ENTITY_BLIP = 0xEA2BE367    -- the modifier the game's scripts give with an entity blip
local blips = {}                  -- player index -> { ped, blip }

local function add(ped)
  local ok, blip = pcall(BlipAddForEntity, STYLE_BUDDY, ped, ENTITY_BLIP, 0, vector3(0.0, 0.0, 0.0), true)
  if ok and blip and blip ~= 0 then return blip end
  return nil
end

-- REMOVE_BLIP takes the address of the variable that holds the blip, and clears it: a string longer than 40 bytes
-- is a buffer of its own (Lua does not share it), so the game may write into it.
local function remove(blip)
  pcall(RemoveBlip, string.pack('<i8', blip) .. string.rep('\0', 56))
end

local function drop(id)
  if blips[id] then
    remove(blips[id].blip)
    blips[id] = nil
  end
end

local reported = false
local function update()
  local seen = {}
  for _, id in ipairs(GetActivePlayers()) do
    if id ~= PlayerId() then
      local ped = GetPlayerPed(id)
      if ped ~= 0 and DoesEntityExist(ped) then
        seen[id] = true
        if blips[id] and blips[id].ped ~= ped then drop(id) end
        if not blips[id] then
          local blip = add(ped)
          if blip then blips[id] = { ped = ped, blip = blip } end
          if not reported then
            print(blip and ('playerblips: blip %d on a player'):format(blip) or 'playerblips: the game made no blip')
            reported = true
          end
        end
      end
    end
  end
  for id in pairs(blips) do
    if not seen[id] then drop(id) end
  end
end

-- VI:MP's client puts the same blips on by itself (player_blips=1 in vimp.ini, the default): then this adds none,
-- so a player never has two. An older client says nothing and this runs as before.
local function clientDoesIt() return GetConvar('vimp_client_player_blips', '0') == '1' end

CreateThread(function()
  local said = false
  while true do
    Wait(1000)
    if clientDoesIt() then
      for id in pairs(blips) do drop(id) end
      if not said then print('playerblips: the client shows the blips itself (player_blips=1): nothing to do'); said = true end
    else
      update()
    end
  end
end)

AddEventHandler('onResourceStop', function(name)
  if name ~= GetCurrentResourceName() then return end
  for id in pairs(blips) do drop(id) end
end)
