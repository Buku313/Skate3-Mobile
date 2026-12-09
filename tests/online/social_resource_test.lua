local handlers,localHandlers,sent={},{},{}
local clock=100000
Skate={GetGameTimer=function() return clock end}
function RegisterNetEvent(name,fn) handlers[name]=fn end
function AddEventHandler(name,fn) localHandlers[name]=fn end
function TriggerClientEvent(name,target,payload) sent[#sent+1]={name=name,target=target,payload=payload} end
local function invoke(id,name,...)
 source=id;handlers[name](...)
end
dofile('server/dedicated/resources/Social/server.lua')
invoke(1,'social:sync');invoke(2,'social:sync')
invoke(1,'social:name','First');invoke(2,'social:name','Second')
sent={};invoke(1,'social:chat','Nice line!');assert(#sent==2)
assert(sent[1].payload.id==1 and sent[1].payload.name=='First')
sent={};invoke(1,'social:chat','Spam');assert(#sent==0)
invoke(2,'social:block',1,true);clock=clock+2000;sent={}
invoke(1,'social:chat','Blocked');assert(#sent==1 and sent[1].target==1)
clock=clock+2000;sent={};invoke(2,'social:chat','Also blocked');assert(#sent==1 and sent[1].target==2)
localHandlers.playerDropped(1);invoke(1,'social:sync');clock=clock+2000;sent={}
invoke(1,'social:chat','New session');assert(#sent==2)
sent={};invoke(0,'social:chat','Invalid');invoke(1,'social:chat',{});invoke(1,'social:chat',string.rep('a',241));assert(#sent==0)
invoke(12,'social:sync');assert(#sent==1) -- roles are not capacity indexes
print('Production social resource: identity, limits, two-way blocks, departure and role reuse passed.')
