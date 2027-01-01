"""Cycle-level simulation of the fast loader: 65C02 drive CPU, IEC bus and ZoomFloppy (needs py65)."""
import os,random,re,sys
import binascii
CHK='chk' in sys.argv; HDW='hdw' in sys.argv; HD='hd' in sys.argv or HDW; BASE=0x60 if HD else 0; ATNI=2 if HD else 1; JOB=0x20 if HD else 0x28
PORT,IFR,IER=(0x8000,0x800D,0x800E) if HD else (0x4001,0x400D,0x400E)
def subprocess_code(b):
    if CHK:
        inc=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','src','turbochk_inc.h')).read()
        code=[int(x) for x in re.search(('hdc' if HD else 'fdc')+r'_%d\[\] = \{([^}]*)\}'%b,inc).group(1).split(',')]
        if HD:
            for i in re.search(r'hdc_base\[\] = \{([^}]*)\}',inc).group(1).split(','): code[int(i)]|=BASE
        return bytes(code)
    if HD:
        inc=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','src','turbohd_inc.h')).read()
        code=[int(x) for x in re.search(('hdw' if HDW else 'hd')+r'_%d\[\] = \{([^}]*)\}'%b,inc).group(1).split(',')]
        for i in re.search(('hdw' if HDW else 'hd')+r'_base\[\] = \{([^}]*)\}',inc).group(1).split(','): code[int(i)]|=BASE
        return bytes(code)
    inc=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','src','turbo_inc.h')).read()
    return bytes(int(x) for x in re.search(r'turbo_%d\[\] = \{([^}]*)\}'%b,inc).group(1).split(','))
from py65.devices.mpu65c02 import MPU
from py65.memory import ObservableMemory
B=int(sys.argv[1]) if len(sys.argv)>1 else 20
CPU=2.0 # MHz
mem=ObservableMemory(); m=MPU(memory=mem)
code=subprocess_code(B)
for i,c in enumerate(code): mem[0x3800+i]=c
class Bus: atn=0;clk=0;dat=0;port=0;ier=0xC3
bus=Bus()
def data(): return bus.dat or (bus.port&2) or (bus.atn and bus.port&0x10)
def clk(): return bus.clk or (bus.port&8)
mem.subscribe_to_read([PORT],lambda a:(0x80 if bus.atn else 0)|(bus.port&0x7a)|(4 if clk() else 0)|(1 if data() else 0))
badbase=[]
def wp(a,v):
    bus.port=v
    if v&0x60!=BASE: badbase.append(v)
mem.subscribe_to_write([PORT],wp)
mem.subscribe_to_read([IER],lambda a:bus.ier|0x80)
def wi(a,v):
    if v&0x80: bus.ier|=v&0x7f
    else: bus.ier&=~v&0xff
mem.subscribe_to_write([IER],wi)
disk={}; flushed=[0]; joblog=[]
# host side as in xum1541 s2.c; every yield is a delay in microseconds
def rb():
    c=0
    for i in range(4):
        while clk(): yield .5
        yield 2; c=c>>1|(0x80 if data() else 0); bus.atn=0; yield .3
        while not clk(): yield .5
        yield 2; c=c>>1|(0x80 if data() else 0); bus.atn=1; yield .3
    return c
def wb(c):
    for i in range(4):
        bus.dat=c&1; yield 2; c>>=1; bus.atn=0
        yield .3
        while clk(): yield .5
        bus.dat=c&1; yield 2; c>>=1; bus.atn=1
        yield .3
        while not clk(): yield .5
    bus.dat=0; yield 2
def packet(cmd,t,s,d,bad=False):
    yield 100
    for c in (cmd,t,s,len(d)//256): yield from wb(c)
    c1=c2=0
    for x in d:
        yield from wb(x); v=c1+x; c1=v&255; c2=(c2+c1+(v>>8))&255
    yield from wb(c1^(1 if bad else 0)); yield from wb(c2)
    yield 100
    return (yield from rb())
res=[]
def host():
    bus.clk=0
    while not clk(): yield 5
    bus.atn=1; yield 20000
    d=random.randbytes(1024); t0=now[0]
    st=yield from packet(2,0,0,d); t1=now[0]
    e=bytearray()
    for i in range(1024): e.append((yield from rb()))
    t2=now[0]; res.append(('echo',st,bytes(e)==d,'%.0f/%.0f Byte/s'%(1024/(t1-t0)*1e6,1024/(t2-t1)*1e6)))
    for n,(t,s) in ((4,(1,0)),(1,(50,255)),(3,(7,13))):
        d=random.randbytes(n*256); st=yield from packet(1,t,s,d)
        if HD and not HDW:
            res.append(('refused',st==0xFF and not disk.get((t,s))))
            for i in range(n): disk[t,s+i]=d[i*256:i*256+256]
            continue
        res.append(('write',n,st,all(disk.get((t,s+i))==d[i*256:i*256+256] for i in range(n))))
    for n,(t_,s_) in ((4,(1,0)),(1,(50,255)),(3,(7,13))):
        yield 100
        for c in (3,t_,s_,n): yield from wb(c)
        yield 100; st=yield from rb(); yield 300; e=bytearray(); t0=now[0]
        for i in range(n*256+2): e.append((yield from rb()))
        c1=c2=0
        for x in e[:-2]: v=c1+x; c1=v&255; c2=(c2+c1+(v>>8))&255
        res.append(('read',n,st,all(disk[t_,s_+i]==bytes(e[i*256:i*256+256]) for i in range(n)),bytes((c1,c2))==bytes(e[-2:]),'%.0f'%(len(e)/(now[0]-t0)*1e6)))
    if CHK:
        for n,(t_,s_) in ((4,(1,0)),(1,(50,255)),(3,(7,13))):
            yield 100
            for c in (4,t_,s_,n): yield from wb(c)
            yield 100; st=yield from rb(); e=bytearray(); t0=now[0]
            for i in range(2*n): e.append((yield from rb()))
            res.append(('checksum',st==0 and all(e[2*i]|e[2*i+1]<<8==binascii.crc_hqx(disk[t_,s_+i],0xFFFF) for i in range(n)),'%.1f ms/block'%((now[0]-t0)/n/1000)))
        yield 100
        for c in (4,99,0,2): yield from wb(c)
        yield 100; st=yield from rb(); res.append(('checksum',st==4,hex(st)))
    yield 100
    for c in (3,99,0,1): yield from wb(c)
    yield 100; st=yield from rb(); res.append(('read error',hex(st)))
    st=yield from packet(1,9,9,random.randbytes(256),True); res.append(('checksum error',hex(st),(9,9) not in disk))
    st=yield from packet(1,99,0,bytes(1024)); res.append(('drive error',hex(st)))
    yield 100
    for c in (0,7,15,0): yield from wb(c)
    st=yield from rb(); res.append(('quit',st,flushed[0])); yield 100; bus.atn=0; bus.dat=0; yield 100; bus.clk=1
for i in range(0xF0,0x100): mem[i]=i^0x5A
now=[0.0]; h=host(); hw=0; before={i:mem[i] for i in list(range(0,0x4000)) }
m.pc=0x3800; m.sp=0xFD; mem[0x1FE]=0xFF; mem[0x1FF]=0x4F; m.p|=4; done=False; lastj=0
while m.pc!=0x5000:
    c=m.processorCycles; m.step(); now[0]+=(m.processorCycles-c)/CPU
    while not done and hw<=now[0]:
        try: hw=max(hw,now[0]-1)+next(h)
        except StopIteration: done=True
    if not m.p&4 and now[0]-lastj>10000:
        lastj=now[0]
        for j in range(31):
            v=mem[JOB+j]
            if v&0x80:
                t,s=mem[0x2800+2*j],mem[0x2801+2*j]; joblog.append((j,v,t,s))
                if v==0xA2: flushed[0]+=1; mem[JOB+j]=0
                elif v==0x80:
                    if (t,s) in disk:
                        for k in range(256): mem[0x300+j*256+k]=disk[t,s][k]
                        mem[JOB+j]=0
                    else: mem[JOB+j]=4
                elif v==0x90: 
                    if t>50: mem[JOB+j]=0x0A
                    else: disk[t,s]=bytes(mem[0x300+j*256+k] for k in range(256)); mem[JOB+j]=0
                else: raise SystemExit('Job?')
    if now[0]>5e6: print('HANGS pc=%04x'%m.pc,res,'P',hex(m.p),'jobs',[hex(mem[JOB+j]) for j in range(31)],'hdr',[mem[0x3b00+i] for i in range(4)],joblog[-6:],'bus',bus.atn,clk(),data(),'x',m.x); sys.exit(1)
for r in res: print(' ',r)
print('  end: port',bus.port,'IER',hex(bus.ier),'I flag',bool(m.p&4))
ok=lambda i:(0xF8<=i<=0xFE and not HD) or 0x100<=i<0x200 or 0x300+B*256<=i<0x700+B*256 or (0x3E00 if CHK else 0x3B00)<=i<(0x3E00 if CHK else 0x3B00)+(0x10 if HD else 6) or JOB+B<=i<JOB+4+B or 0x2800+2*B<=i<0x2808+2*B
print('  foreign memory:',[hex(i) for i in before if before[i]!=mem[i] and not ok(i)])
foreign=[i for i in before if before[i]!=mem[i] and not ok(i)]
sys.exit(1 if foreign or bus.port!=0x10|BASE or badbase or m.p&4 or any(r[0]in('refused','checksum') and not r[1] or r[0]=='read' and not(r[3] and r[4]) for r in res) or any(r[0] in('echo','write') and r[-1 if r[0]=='write' else 2] is not True for r in res) else 0)
