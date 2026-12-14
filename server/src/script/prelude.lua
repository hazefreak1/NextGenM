-- NextGenM script runtime: loaded into every resource's Lua state before its
-- scripts. Event handlers, threads, timers and commands work like in FiveM.
-- Functions starting with __ngm are called by the server; do not use them.
local native = __ngm
__ngm = nil

local handlers = {}   -- event name -> list of handler records
local net_events = {} -- event name -> true (may come from clients)
local commands = {}   -- command name -> function
local threads = {}    -- { co = coroutine, wake = ms }
local now_ms = 0
local cancelled = false

local function report(where, err)
    print(("^1error in %s: %s^7"):format(where, tostring(err)))
end

function AddEventHandler(name, fn)
    assert(type(name) == "string", "AddEventHandler: event name must be a string")
    assert(type(fn) == "function", "AddEventHandler: handler must be a function")
    local list = handlers[name]
    if not list then
        list = {}
        handlers[name] = list
    end
    local rec = { name = name, fn = fn }
    list[#list + 1] = rec
    return rec
end

function RemoveEventHandler(rec)
    local list = rec and handlers[rec.name]
    if not list then return end
    for i, r in ipairs(list) do
        if r == rec then
            table.remove(list, i)
            return
        end
    end
end

-- Allows clients to trigger this event (with TriggerServerEvent).
function RegisterNetEvent(name, fn)
    assert(type(name) == "string", "RegisterNetEvent: event name must be a string")
    net_events[name] = true
    if fn then return AddEventHandler(name, fn) end
end
RegisterServerEvent = RegisterNetEvent

-- Runs the handlers of all resources (right after the current handler).
function TriggerEvent(name, ...)
    native.trigger_event(name, ...)
end

-- target: player id, or -1 for everyone.
function TriggerClientEvent(name, target, ...)
    native.client_event(name, target, ...)
end
TriggerLatentClientEvent = function(name, target, _bps, ...)
    native.client_event(name, target, ...)
end

function CancelEvent() cancelled = true end
function WasEventCanceled() return cancelled end

function RegisterCommand(name, fn, restricted)
    assert(type(name) == "string" and name:match("^[%w_%-]+$"), "RegisterCommand: invalid command name")
    assert(type(fn) == "function", "RegisterCommand: handler must be a function")
    commands[name:lower()] = fn
    native.register_command(name:lower(), restricted and true or false)
end

function CreateThread(fn)
    assert(type(fn) == "function", "CreateThread: needs a function")
    threads[#threads + 1] = { co = coroutine.create(fn), wake = now_ms }
end

function Wait(ms)
    local _, main = coroutine.running()
    if main then error("Wait() only works inside CreateThread / SetTimeout", 2) end
    coroutine.yield(tonumber(ms) or 0)
end

function SetTimeout(ms, fn)
    CreateThread(function()
        Wait(ms)
        fn()
    end)
end

function GetGameTimer() return now_ms end

-- exports('name', fn) offers a function to other resources;
-- exports.resource:name(...) or exports['resource']:name(...) calls one.
local export_proxies = {}
exports = setmetatable({}, {
    __call = function(_, name, fn)
        assert(type(name) == "string" and type(fn) == "function", "exports(name, function)")
        native.export_register(name, fn)
    end,
    __index = function(_, res)
        local proxy = export_proxies[res]
        if proxy then return proxy end
        proxy = setmetatable({}, {
            __index = function(p, fname)
                return function(first, ...)
                    if first == p then return native.export_call(res, fname, ...) end
                    return native.export_call(res, fname, first, ...)
                end
            end,
        })
        export_proxies[res] = proxy
        return proxy
    end,
})

Citizen = {
    CreateThread = CreateThread,
    Wait = Wait,
    SetTimeout = SetTimeout,
    Trace = function(s) print(s) end,
}

-- ------------------------------------------------------------ called by the server

function __ngm_dispatch(name, src, ...)
    cancelled = false
    local list = handlers[name]
    if not list then return false end
    local copy = { table.unpack(list) }
    local prev = source
    source = src
    for _, rec in ipairs(copy) do
        local ok, err = xpcall(rec.fn, debug.traceback, ...)
        if not ok then report("event '" .. name .. "'", err) end
    end
    source = prev
    return cancelled
end

function __ngm_is_net(name)
    return net_events[name] == true
end

function __ngm_command(name, src, args, raw)
    local fn = commands[name]
    if not fn then return false end
    local prev = source
    source = src
    local ok, err = xpcall(fn, debug.traceback, src, args, raw)
    source = prev
    if not ok then report("command '/" .. name .. "'", err) end
    return true
end

function __ngm_tick(t)
    now_ms = t
    if #threads == 0 then return end
    local run = threads
    threads = {}
    for _, th in ipairs(run) do
        if th.wake <= t then
            local ok, res = coroutine.resume(th.co)
            if not ok then
                report("thread", debug.traceback(th.co, res))
            elseif coroutine.status(th.co) ~= "dead" then
                th.wake = t + (tonumber(res) or 0)
                threads[#threads + 1] = th
            end
        else
            threads[#threads + 1] = th
        end
    end
    -- (threads created while these ran were added to the new list already)
end
