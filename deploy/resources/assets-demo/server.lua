-- Uses a data file the clients download as well.
local spawns = json.decode(LoadResourceFile(GetCurrentResourceName(), 'data/spawnpoints.json') or '[]') or {}
print(('%d spawn points loaded'):format(#spawns))

AddEventHandler('playerJoining', function()
    local p = spawns[math.random(#spawns)]
    if p then
        -- tells the client which downloaded file it can use, and moves the player
        TriggerClientEvent('assets-demo:ready', source, 'data/spawnpoints.json')
        TeleportPlayer(source, p.x, p.y, p.z, p.heading)
    end
end)

-- clients can send this event (TriggerServerEvent on the client)
RegisterNetEvent('assets-demo:hello', function(text)
    print(('%s says: %s'):format(GetPlayerName(source), tostring(text)))
end)
