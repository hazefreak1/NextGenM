# Client Scripting

On modded servers, `client_script`, `shared_script`, and `files` entries can run or provide data on every client.

## Execution

1. The server sends a manifest.
2. The client downloads missing or changed files.
3. SHA-256 is checked before use.
4. Client resources run in manifest order.
5. The server starts `playerJoining` after each resource is ready.

Files may be at most 64 MiB. A client caches at most 512 MiB per server.

## Sandboxed API

Available:

- `string`, `table`, `math`, `coroutine`, `utf8`, `json`
- events, threads, timers and commands
- selected player/entity functions

Unavailable:

- `io`, `os`, `require`, `dofile`, `loadfile`
- network sockets
- precompiled Lua bytecode

Calls longer than 2 seconds are stopped and the stop is not catchable by `pcall`.

## Example

```lua
local points = json.decode(
    LoadResourceFile(GetCurrentResourceName(), 'data/spawnpoints.json')
)

RegisterNetEvent('myres:spawn', function(index)
    local point = points[index]
    SetEntityCoords(PlayerPedId(), point.x, point.y, point.z, point.heading)
    ShowNotification('Welcome!')
    TriggerServerEvent('myres:spawned', index)
end)

RegisterCommand('respawn', function()
    local point = points[1]
    SetEntityCoords(PlayerPedId(), point.x, point.y, point.z)
end)
```

## Common functions

| Function | Purpose |
|---|---|
| `PlayerPedId`, `PlayerId` | Local ped/player |
| `GetPlayerServerId` | Server ID for local player |
| `GetEntityCoords`, `GetEntityHeading` | Position and heading |
| `SetEntityCoords` | Teleport |
| `SpawnVehicle` | Spawn a vehicle |
| `IsPedInAnyVehicle` | Vehicle state |
| `GetPlayers`, `GetActivePlayers` | Visible players |
| `GetPlayerName` | Player name |
| `GetPlayerHealth/Armour/Weapon` | State |
| `IsPlayerAiming/Shooting/Jumping/Crouching/Dead` | State |
| `ShowNotification` | User notification |
| `RegisterCommand`, `ExecuteCommand` | Client/server commands |
| `LoadResourceFile` | Read downloaded resource data |
| `GetCurrentResourceName`, `vector3`, `json.*`, `print` | Resource helpers |

## Networking and events

```lua
RegisterNetEvent('example:event', function(...) end)
TriggerServerEvent('example:event', ...)
TriggerEvent('example:local', ...)
```

Server events reach registered client Lua resources first and are then passed to `ngm_game_api.server_event` by the platform adapter.

Built-in events:

| Event | Arguments | Effect |
|---|---|---|
| `ngm:teleport` | x, y, z[, heading] | Teleport local ped or vehicle |
| `ngm:spawnVehicle` | model key | Spawn and enter a vehicle |
| `ngm:notify` | text | Show a notification |

On PS5, script output is logged to `/data/nextgenm/client.log`. Clients may disable scripts with `no_client_scripts`; files remain downloadable.
