-- A large event up and down again, as latent events.
local sent = string.rep('abcdefghij', 6000)

RegisterNetEvent('ports:down', function(text)
	print(('latent echo: %d bytes, %s'):format(#text, text == sent and 'the same' or 'DIFFERENT'))
end)

CreateThread(function()
	Wait(500)
	TriggerLatentServerEvent('ports:up', 40000, sent)
end)
