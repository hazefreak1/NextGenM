-- Uses a data file the clients download as well.
local spawns = json.decode(LoadResourceFile(GetCurrentResourceName(), 'data/spawnpoints.json') or '[]') or {}
print(('%d spawn points loaded'):format(#spawns))

AddEventHandler('playerJoining', function()
    if #spawns == 0 then return end
    -- the client script reads the same file it downloaded and moves the player
    TriggerClientEvent('assets-demo:spawn', source, math.random(#spawns))
end)

-- clients can send this event (TriggerServerEvent in client.lua)
RegisterNetEvent('assets-demo:hello', function(text)
    print(('%s says: %s'):format(GetPlayerName(source), tostring(text)))
end)
