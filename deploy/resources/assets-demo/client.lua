-- Client script: downloaded by every client and stored in its cache.
-- Note: the console does not run client Lua yet (planned); today clients use
-- the built-in client events (see docs/SCRIPTING.md) and downloaded data files.
AddEventHandler('assets-demo:ready', function(file)
    print('spawn points are in ' .. file)
end)
