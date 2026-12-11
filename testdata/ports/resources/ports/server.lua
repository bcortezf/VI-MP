RegisterNetEvent('ports:up', function(text)
	print(('latent from %s: %d bytes'):format(source, #text))
	TriggerLatentClientEvent('ports:down', source, 40000, text)
end)
