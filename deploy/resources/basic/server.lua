-- Basic server commands. Copy this resource as a starting point for your own.

local motd = GetConvar('motd', 'Welcome!')

AddEventHandler('playerConnecting', function(name)
    print(('%s is connecting (id %d, %s)'):format(name, source, GetPlayerPlatform(source)))
end)

-- the client has all resource files: it is in the world now
AddEventHandler('playerJoining', function(name)
    SendNotice(source, motd)
    SendChatMessage(-1, 'Server', name .. ' joined the server')
end)

AddEventHandler('playerDropped', function(reason)
    SendChatMessage(-1, 'Server', ('%s left (%s)'):format(GetPlayerName(source) or '?', reason))
end)

RegisterCommand('help', function(src)
    SendChatMessage(src, 'Server', '/players, /tp <x> <y> <z>, /car <model key>, /me <text>')
end)

RegisterCommand('players', function(src)
    local names = {}
    for _, id in ipairs(GetPlayers()) do
        names[#names + 1] = ('#%d %s'):format(id, GetPlayerName(id))
    end
    local text = ('%d/%d: %s'):format(#names, GetMaxPlayers(), table.concat(names, ', '))
    if src == 0 then print(text) else SendChatMessage(src, 'Server', text) end
end)

RegisterCommand('tp', function(src, args)
    local x, y, z = tonumber(args[1]), tonumber(args[2]), tonumber(args[3])
    if src == 0 or not (x and y and z) then
        SendChatMessage(src, 'Server', 'Usage: /tp <x> <y> <z>')
        return
    end
    TeleportPlayer(src, x, y, z)
end)

RegisterCommand('car', function(src, args)
    if src == 0 or not args[1] then
        SendChatMessage(src, 'Server', 'Usage: /car <model key, e.g. 0x1A57DBC37E9F7092>')
        return
    end
    local ok, err = pcall(SpawnVehicle, src, args[1])
    if not ok then SendChatMessage(src, 'Server', 'Invalid model key') end
end)

RegisterCommand('me', function(src, args)
    if src == 0 or #args == 0 then return end
    SendChatMessage(-1, '* ' .. GetPlayerName(src), table.concat(args, ' '))
end)

-- an admin command: admins in the chat and the server console
RegisterCommand('announce', function(_, args)
    SendNotice(-1, table.concat(args, ' '))
end, true)
