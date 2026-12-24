"""Convert every model used by the worlds to a Blender-ready cache: <out>/models/<key>.json + <out>/tex/*.png
Coordinates already mapped game(x,y,z) -> Blender(x,z,y) with winding reversed (the axis swap is a mirror)."""
import sys,os,json,glob,re
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import mdl2
root,scenes,out=sys.argv[1],sys.argv[2],sys.argv[3]
os.makedirs(out+'/models',exist_ok=True); os.makedirs(out+'/tex',exist_ok=True)
ms=set()
for f in glob.glob(scenes+'/*_scene.json'):
    for o in json.load(open(f))['objects']:
        if o.get('model'): ms.add(o['model'])
def key(m): return re.sub(r'[^A-Z0-9_]+','_',m.upper().replace('GAME DATA\\',''))[:-4]
texdone={}
bad=0
for m in sorted(ms):
    try:
        M=mdl2.load(os.path.join(root,*m.split('\\')))
        pngs=mdl2.export_textures(M, os.path.join(root,'GAME DATA'), out+'/tex')
        g=M['groups'][0]
        meshes=[]
        for me in g['meshes']:
            V=me['verts']
            meshes.append(dict(
                v=[round(c,4) for p,n,uv in V for c in (p[0],p[2],p[1])],
                uv=[round(c,4) for p,n,uv in V for c in (uv[0],1-uv[1])],
                f=[i for a,b,c in me['tris'] for i in (a,c,b)],
                tex=pngs.get(me.get('texture'))))
        json.dump(dict(name=m,meshes=meshes),open(out+'/models/'+key(m)+'.json','w'),separators=(',',':'))
    except Exception as e:
        bad+=1; print('FAIL',m,e)
print(len(ms),'models',bad,'failed')
