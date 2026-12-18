# Server Scripting

Modded servers run Lua 5.4 resources. Each resource has one Lua state and a `fxmanifest.lua`.

## Resource layout

```text
resources/
└── example/
    ├── fxmanifest.lua
    ├── server.lua
    ├── client.lua
    └── data/
        └── spawnpoints.json
```

```lua
fx_version 'cerulean'
game 'gta6'
author 'Your Name'
description 'Example resource'
version '1.0.0'

shared_script 'config.lua'
server_script 'server.lua'
client_script 'client.lua'
files {
    'data/*.json',
    'stream/**'
}
```

Unknown manifest entries are accepted and ignored. `__resource.lua` is also supported.

## Resource types

- `server_script(s)` run only on the server.
- `client_script(s)` run on every client after download.
- `shared_script(s)` run on the server and are downloaded for clients.
- `files` are downloaded and cached by clients.

The shipped examples are:

- `basic` - help, players, teleport, vehicle, chat and welcome commands
- `assets-demo` - client data files and server/client events

## Events

```lua
AddEventHandler('playerJoining', function(name)
    print(('Player %s joined'):format(name))
end)
```

| Event | Arguments | When |
|---|---|---|
| `playerConnecting` | name | Player passed the session |
| `playerJoining` | name | Player has all files |
| `playerDropped` | reason | Player left |
| `chatMessage` | author, text | Chat message received |
| `onResourceStart` | resource name | Resource started |
| `onResourceStop` | resource name | Resource stopped |
| `ngm:playerDied` | none | Health is zero or dead flag is set |
| `ngm:playerEnteredVehicle` | model, seat, owner | Player entered |
| `ngm:playerLeftVehicle` | none | Player exited |

Functions:

```lua
local handle = AddEventHandler('myEvent', function(a, b) end)
RemoveEventHandler(handle)
TriggerEvent('myEvent', 1, 'text')
TriggerClientEvent('myResource:show', -1, 'Hello')
RegisterNetEvent('myResource:getSave', function()
    -- source is the requesting player ID
end)
```

`CancelEvent()` cancels the current event. `chatMessage` cancellation hides the chat line.

## Commands

```lua
RegisterCommand('heal', function(source, args, raw)
    SendNotice(source, 'You typed: ' .. raw)
end)

RegisterCommand('restartall', function()
    ExecuteCommand('restart *')
end, true)
```

The third argument to `RegisterCommand` restricts access to admins and the server console.

## Threads and timers

```lua
CreateThread(function()
    while true do
        Wait(60000)
        SendNotice(-1, 'One minute has passed')
    end
end)

SetTimeout(5000, function()
    print('Five seconds later')
end)
```

`Citizen.CreateThread`, `Citizen.Wait`, and `Citizen.SetTimeout` are aliases. `GetGameTimer()` returns milliseconds since scripts started.

## Players

```lua
for _, id in ipairs(GetPlayers()) do
    print(id, GetPlayerName(id), GetPlayerPlatform(id))
end
```

Important functions:

| Function | Result |
|---|---|
| `GetPlayers` | Player IDs |
| `GetNumPlayerIndices`, `GetMaxPlayers` | Counts |
| `DoesPlayerExist` | Existence |
| `GetPlayerName`, `GetPlayerPlatform`, `GetPlayerEndpoint` | Name/platform/IP |
| `GetPlayerCoords`, `GetPlayerHeading`, `GetPlayerSpeed` | Position/orientation/speed |
| `GetPlayerVehicle`, `GetPlayerModel` | Vehicle/ped model |
| `GetPlayerHealth`, `GetPlayerArmour`, `GetPlayerWeapon` | Player values or `nil` |
| `IsPlayerAiming/Shooting/Jumping/Crouching/Reloading/Dead/InVehicle` | Boolean state |
| `GetPlayerVehicleState` | Vehicle details |
| `GetPlayerIdentifiers`, `GetPlayerAccountId` | Identity |
| `IsPlayerAdmin`, `DropPlayer`, `BanPlayer` | Administration |
| `SetPlayerModel`, `TeleportPlayer`, `SpawnVehicle` | Game actions |
| `SendNotice`, `SendChatMessage` | User messages |

## Server and storage functions

| Function | Purpose |
|---|---|
| `GetServerName`, `GetCurrentResourceName` | Names |
| `GetConvar`, `GetConvarInt` | Read `[convars]` |
| `LoadResourceFile`, `SaveResourceFile` | Read/write resource files safely |
| `json.encode`, `json.decode` | JSON |
| `print` | Server log |
| `ExecuteCommand` | Run a server console command |
| `SetResourceKvp*`, `GetResourceKvp*`, `DeleteResourceKvp` | Persistent per-resource data |

KVP data is stored at `data_dir/kvp/<resource>.json`.

## Exports

```lua
-- bank resource
exports('pay', function(playerId, amount)
    return true
end)
```

```lua
local ok = exports.bank:pay(source, 50)
local ok2 = exports['bank']:pay(source, 50)
```

## Downloads

For each modded join:

1. The server sends file ID, size and SHA-256.
2. The client downloads missing or changed files.
3. The client verifies SHA-256.
4. The server runs `playerJoining`.

The limits are:

- 64 MiB per file,
- `max_download_mb` total download,
- `download_rate_kb` per player,
- 512 MiB client cache per server.

Hot reload restarts resources and sends a changed manifest when `hot_reload = true`.

## Security and limits

- Resources do not receive network sockets.
- Script calls longer than 2 seconds are stopped.
- A resource can use up to 256 MiB.
- Each player may trigger at most 50 script events per second.
- Install only resources you trust; they execute with server privileges.
