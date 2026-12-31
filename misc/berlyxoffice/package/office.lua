-- OpenBerlyx creates the display channel for the gui command. Ask for the
-- first configuration before the dynamic loader starts its own work.
_receive()
local start, problem = package.loadlib("/Home/.fix/office-native.so", "luaopen_berlyxoffice")
assert(start, problem)
start()
