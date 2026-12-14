-- Client script: downloaded by every client, checked, cached – and run there
-- (Lua 5.4, sandboxed). It uses a file of this resource that was downloaded
-- with it: the spawn points.
local spawns = json.decode(LoadResourceFile(GetCurrentResourceName(), 'data/spawnpoints.json') or '[]') or {}

AddEventHandler('onClientResourceStart', function(name)
    if name == GetCurrentResourceName() then
        print(('%d spawn points from the downloaded file'):format(#spawns))
    end
end)

-- the server picks a spawn point; the client moves the player there
RegisterNetEvent('assets-demo:spawn', function(index)
    local p = spawns[index]
    if not p then return end
    SetEntityCoords(PlayerPedId(), p.x, p.y, p.z, p.heading)
    ShowNotification(('Spawned at point %d of %d'):format(index, #spawns))
    TriggerServerEvent('assets-demo:hello', ('loaded %d spawn points'):format(#spawns))
end)
