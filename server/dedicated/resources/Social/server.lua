-- Session social state is owned by the server. Network source is supplied by
-- the admitted connection, never by a player-supplied role field.
local users = {}
local function now() return Skate.GetGameTimer() end
local function clean(value, limit)
    if type(value) ~= 'string' or #value > limit then return nil end
    value = value:gsub('%c', ''):match('^%s*(.-)%s*$')
    if value == '' then return nil end
    local valid = utf8.len(value)
    if not valid then return nil end
    return value
end
local function ensure(id)
    if type(id) ~= 'number' or id < 1 or id > 65534 then return nil end
    if not users[id] then
        users[id] = {name='Skater '..id, blocked={}, lastChat=-10000, lastReport=-60000}
    end
    return users[id]
end
local function roster(id)
    local players = {}
    for role, user in pairs(users) do
        players[#players+1] = {id=role, name=user.name, blocked=users[id] and users[id].blocked[role] or false}
    end
    table.sort(players,function(a,b) return a.id<b.id end)
    TriggerClientEvent('social:roster',id,{self=id,players=players})
end
local function refresh()
    for id in pairs(users) do roster(id) end
end
RegisterNetEvent('social:sync',function()
    local id=source
    if ensure(id) then roster(id) end
end)
RegisterNetEvent('social:name',function(name)
    local id=source
    local user=ensure(id)
    name=clean(name,32)
    if not user or not name then return end
    user.name=name
    refresh()
end)
RegisterNetEvent('social:chat',function(message)
    local id=source
    local user=ensure(id)
    message=clean(message,240)
    if not user or not message or now()-user.lastChat<1500 then return end
    user.lastChat=now()
    for recipient,other in pairs(users) do
        if not other.blocked[id] and not user.blocked[recipient] then
            TriggerClientEvent('social:chat',recipient,{id=id,name=user.name,text=message})
        end
    end
end)
RegisterNetEvent('social:block',function(target,enabled)
    local id=source
    local user=ensure(id)
    if not user or type(target)~='number' or target==id or not users[target] or type(enabled)~='boolean' then return end
    user.blocked[target]=enabled or nil
    roster(id)
end)
RegisterNetEvent('social:report',function(target,reason)
    local id=source
    local user=ensure(id)
    reason=clean(reason,240)
    if not user or not users[target] or target==id or not reason or now()-user.lastReport<30000 then return end
    user.lastReport=now()
    -- Private review audit only. Persistent account-linked reports are required
    -- before opening this server publicly.
    print('[social-report] reporter='..id..' target='..target..' reason='..reason)
    TriggerClientEvent('social:notice',id,'Report sent to server moderators.')
end)
AddEventHandler('playerDropped',function(id)
    users[id]=nil
    for _,user in pairs(users) do user.blocked[id]=nil end
    refresh()
end)
