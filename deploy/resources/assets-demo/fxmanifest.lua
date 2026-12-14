fx_version 'cerulean'
game 'gta6'
author 'NextGenM'
description 'Shows how clients download files of a resource'
version '1.0.0'

server_script 'server.lua'
-- Everything below is downloaded by every client on joining (and cached:
-- unchanged files are not downloaded again).
client_script 'client.lua'
files {
    'data/*.json',
}
