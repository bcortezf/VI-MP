fx_version 'cerulean'
game 'gta5'
lua54 'yes'

name 'vimp-trainer'
description 'VI:MP trainer: vehicles, teleport, health, weapons, and the server-wide time and weather'
version '1.0.0'

shared_script 'config.lua'
client_script 'client.lua'
server_script 'server.lua'

ui_page 'html/index.html'
files {
	'html/index.html',
	'html/style.css',
	'html/app.js',
	'html/fonts/*.ttf',
}
