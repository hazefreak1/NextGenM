-- Reads a FiveM-style fxmanifest.lua. Known entries are collected; any other
-- entry (fx_version, game, author, ui_page, ...) is accepted and kept as text.
local m = { server = {}, client = {}, shared = {}, files = {}, meta = {}, deps = {} }

local function adder(list)
    return function(v)
        if type(v) == "table" then
            for _, x in ipairs(v) do list[#list + 1] = tostring(x) end
        elseif v ~= nil then
            list[#list + 1] = tostring(v)
        end
    end
end

server_script = adder(m.server)
server_scripts = server_script
client_script = adder(m.client)
client_scripts = client_script
shared_script = adder(m.shared)
shared_scripts = shared_script
file = adder(m.files)
files = file
dependency = adder(m.deps)
dependencies = dependency

setmetatable(_G, {
    __index = function(_, key)
        return function(v)
            if type(v) ~= "table" and v ~= nil then m.meta[key] = tostring(v) end
            -- allow `data_file 'X' 'y'` style chains
            return function() end
        end
    end,
})

__ngm_manifest = m
