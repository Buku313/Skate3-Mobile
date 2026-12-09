import socket,struct,time,json,urllib.request
import argparse
parser=argparse.ArgumentParser(description='Explicit live UDP admission/retry regression; creates two temporary clients, not a gameplay test.')
parser.add_argument('host');parser.add_argument('--port',type=int,default=27200)
args=parser.parse_args()
server=(args.host,args.port)
def packet(kind,role,session,payload):
 return struct.pack('<IHBBHHHHIIIIQ',0x324d334b,12,kind,0,40,len(payload),role,0,session,1,0,0,1)+payload
clients=[]
for nonce in [0x123400005555,0x678900009999]:
 s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.connect(server);s.settimeout(3)
 s.send(packet(11,1,1,struct.pack('<QQQ',0x534633504f525431,0,nonce)))
 ack=s.recv(1200);role,status,reserved,session,port=struct.unpack('<HBBIH',ack[40:]);assert status==0
 clients.append((s,role,session));s.send(packet(10,role,session,struct.pack('<Qfff',0x534633504f525431,1,2,3)))
a,b=clients
# Retry registration without a new presence beacon. Existing routing must survive.
a[0].send(packet(11,a[1],a[2],struct.pack('<QQQ',0x534633504f525431,0,0x123400005555)))
ack=a[0].recv(1200);role,status,reserved,session,port=struct.unpack('<HBBIH',ack[40:]);assert (role,status,session)==(a[1],0,a[2])
body=struct.pack('<fffI',1,2,3,1)+struct.pack('<QI16f',123,0,*([0]*15+[1]))
frame=struct.pack('<IHHIIIIHH',0x52463353,1,28+len(body),a[1],a[2],1,len(body),0,1)+body
a[0].send(frame);received=b[0].recv(1500);assert received==frame
print('Real server admission, same-world routing and exact frame delivery passed; synthetic clients, not gameplay.')
for s,_,_ in clients:s.close()
