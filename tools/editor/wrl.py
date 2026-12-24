import struct,sys
def cstr(b): return b.split(b'\0')[0].decode('latin1')
def records(d):
    assert d[:4]==b'RC2W'
    ver=struct.unpack_from('<I',d,4)[0]; o=8; out=[]
    while o<len(d):
        assert d[o:o+4]==b'OBMG',hex(o)
        cls=cstr(d[o+4:o+0x20]); size=struct.unpack_from('<I',d,o+0x20)[0]
        body=d[o+0x24:o+0x24+size]
        flags=struct.unpack_from('<I',body,0)[0]
        r=dict(off=o,clsraw=d[o+4:o+0x20],cls=cls,size=size,flags=flags,layer=(flags>>5)&0xff,name=cstr(body[4:0x1c]),parent=cstr(body[0x1c:0x34]),body=body)
        if size>=0x50 and cls not in ('cCamera','cLayerManager'):
            r['pos']=struct.unpack_from('<3f',body,0x34); r['quat']=struct.unpack_from('<4f',body,0x40)
        out.append(r); o+=0x24+size
    return ver,out
if __name__=='__main__':
    d=open(sys.argv[1],'rb').read(); ver,rs=records(d)
    print('version',ver,len(rs),'records')
    want=sys.argv[2] if len(sys.argv)>2 else None
    n=int(sys.argv[3]) if len(sys.argv)>3 else 2
    for r in rs:
        if want and r['cls']!=want: continue
        print(hex(r['off']),r['cls'],r['size'],'L%d'%r['layer'],hex(r['flags']),repr(r['name']),repr(r['parent']),r.get('pos'))
        if want and n>0:
            n-=1; b=r['body']
            for i in range(0x34,len(b),16):
                ws=struct.unpack_from('<%dI'%(min(16,len(b)-i)//4),b,i)
                print('   %04x '%i+' '.join('%08x'%w for w in ws).ljust(36),' '.join(('%.3g'%struct.unpack('<f',struct.pack('<I',w))[0]) if 0x30000000<(w&0x7fffffff)<0x4a000000 else str(w) for w in ws), ''.join(chr(x) if 32<=x<127 else '.' for x in b[i:i+16]))

def write(ver,rs):
    out=[b'RC2W',struct.pack('<I',ver)]
    for r in rs:
        cls=r['cls'].encode().ljust(0x1c,b'\0') if 'clsraw' not in r else r['clsraw']
        out+= [b'OBMG',cls,struct.pack('<I',len(r['body'])),r['body']]
    return b''.join(out)
