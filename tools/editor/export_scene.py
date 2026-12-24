"""Export a world (.WRL + every terrain it references) to <out>_scene.json + <out>_t<i>.bin for the Blender importer.
usage: python3 export_scene.py <WORLD.WRL> <extracted root containing 'GAME DATA'> <out_prefix>"""
import sys,json,struct,os; sys.path.insert(0,os.path.dirname(__file__))
import wrl,tdf,numpy as np
w,root,out=sys.argv[1:4]
v,rs=wrl.records(open(w,'rb').read())
lm=[r for r in rs if r['cls']=='cLayerManager'][0]['body']
layers=[wrl.cstr(lm[0x58+i*0x18:0x70+i*0x18]) for i in range(28)]
objs=[]
for r in rs:
    o=dict(cls=r['cls'],name=r['name'],parent=r['parent'],layer=r['layer']); b=r['body']
    if 'pos' in r: o['pos']=r['pos']; o['quat']=r['quat']
    import re
    m=re.search(rb'(?i)game data\\[ -~]*?\.md2',b)
    if m: o['model']=m.group(0).decode('latin1').upper()
    if r['cls']=='cSpline':
        n=struct.unpack_from('<I',b,0x38)[0]; o['points']=[struct.unpack_from('<3f',b,0x44+i*32) for i in range(n)]
    if r['cls']=='cAIQuad': o['quad']=[struct.unpack_from('<3f',b,0x34+i*12) for i in range(4)]
    if r['cls']=='cCheckPoint': o['gate']=[struct.unpack_from('<3f',b,0x108+i*12) for i in range(4)]
    objs.append(o)
terrains=[]
for r in rs:
    if r['cls']!='cLegoTerrain': continue
    b=r['body']; path=wrl.cstr(b[0x5c:0xdc]).replace('\\','/')
    sp,hm=struct.unpack_from('<2f',b,0xe0)
    real=os.path.join(root,*[p for p in path.upper().split('/')],'TERRDATA.TDF')
    T=tdf.load(real)
    H=T['grid'][:,:,0].astype(np.float32)*T['scale']*hm+r['pos'][1]      # height = u16 * scale * hmul + terrain Y
    fn='%s_t%d.bin'%(out,len(terrains)); H[::2,::2].astype('<f4').tofile(fn)  # every 2nd vertex; row = game X, col = game Z
    n=(T['w']-1)//2+1
    terrains.append(dict(layer=r['layer'],file=os.path.basename(fn),n=n,spacing=sp*2,origin=-(T['w']//2)*sp,path=path))
json.dump(dict(layers=layers,objects=objs,terrains=terrains),open(out+'_scene.json','w'))
print(len(objs),'objects',len(terrains),'terrains')
