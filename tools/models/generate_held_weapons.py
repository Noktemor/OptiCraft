#!/usr/bin/env python3
"""Extrude the project's original tool pixels into a thin voxel-held model."""
import io,json,math,struct
from pathlib import Path
from PIL import Image

def emit(sprite,destination):
    w,h=sprite.size
    px=sprite.load()
    solid={(x,y) for y in range(h) for x in range(w) if px[x,y][3]>=128}
    step=.046;thickness=.055;gx=2.4;gy=h-2.4
    invsqrt2=1/math.sqrt(2)
    def point(x,y,z):
        return ((x-gx+y-gy)*step*invsqrt2,(x-gx-y+gy)*step*invsqrt2,z)
    positions=[];normals=[];uv=[];indices=[]
    def quad(vertices,texel):
        p=[point(*v) for v in vertices]
        a=[p[1][i]-p[0][i] for i in range(3)]
        b=[p[2][i]-p[0][i] for i in range(3)]
        n=[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
        length=math.sqrt(sum(x*x for x in n));n=[x/length for x in n]
        i=len(positions);positions.extend(p);normals.extend([n]*4)
        u=(texel[0]+.5)/w;v=(texel[1]+.5)/h;uv.extend([(u,v)]*4)
        indices.extend([i,i+1,i+2,i,i+2,i+3])
    z=thickness*.5
    for x,y in sorted(solid,key=lambda p:(p[1],p[0])):
        corners=[(x,y),(x,y+1),(x+1,y+1),(x+1,y)]
        quad([(u,v,z) for u,v in corners],(x,y))
        quad([(u,v,-z) for u,v in reversed(corners)],(x,y))
        # Edges follow the front polygon, reversed on the outer face.
        neighbors=[(x-1,y),(x,y+1),(x+1,y),(x,y-1)]
        for i,neighbor in enumerate(neighbors):
            if neighbor in solid:continue
            a=corners[i];b=corners[(i+1)%4]
            quad([(b[0],b[1],z),(a[0],a[1],z),(a[0],a[1],-z),(b[0],b[1],-z)],(x,y))
    blob=bytearray();views=[];accessors=[]
    def put(data,target=None):
        while len(blob)%4:blob.append(0)
        view={'buffer':0,'byteOffset':len(blob),'byteLength':len(data)}
        if target:view['target']=target
        blob.extend(data);views.append(view);return len(views)-1
    def vector(seq,kind,minimum=False):
        flat=[v for p in seq for v in p]
        view=put(struct.pack('<'+'f'*len(flat),*flat),34962)
        a={'bufferView':view,'componentType':5126,'count':len(seq),'type':kind}
        if minimum:
            a['min']=[min(t[i] for t in seq) for i in range(len(seq[0]))]
            a['max']=[max(t[i] for t in seq) for i in range(len(seq[0]))]
        accessors.append(a);return len(accessors)-1
    pa=vector(positions,'VEC3',True);na=vector(normals,'VEC3');ta=vector(uv,'VEC2')
    ii=put(struct.pack('<'+'H'*len(indices),*indices),34963)
    accessors.append({'bufferView':ii,'componentType':5123,'count':len(indices),'type':'SCALAR'});ia=len(accessors)-1
    png=io.BytesIO();sprite.save(png,format='PNG');img=put(png.getvalue())
    while len(blob)%4:blob.append(0)
    doc={'asset':{'version':'2.0','generator':'OptiCraft original voxel tool extrusion'},
      'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'mesh':0,'name':destination.stem}],
      'meshes':[{'primitives':[{'attributes':{'POSITION':pa,'NORMAL':na,'TEXCOORD_0':ta},'indices':ia,'material':0}]}],
      'materials':[{'name':'Original pixel colors','pbrMetallicRoughness':{'baseColorTexture':{'index':0},'metallicFactor':0,'roughnessFactor':1}}],
      'textures':[{'source':0,'sampler':0}],'images':[{'bufferView':img,'mimeType':'image/png'}],
      'samplers':[{'magFilter':9728,'minFilter':9728,'wrapS':33071,'wrapT':33071}],
      'buffers':[{'byteLength':len(blob)}],'bufferViews':views,'accessors':accessors}
    data=json.dumps(doc,separators=(',',':')).encode()
    data+=b' '*(-len(data)%4)
    result=struct.pack('<4sII',b'glTF',2,12+8+len(data)+8+len(blob))+struct.pack('<I4s',len(data),b'JSON')+data+struct.pack('<I4s',len(blob),b'BIN\0')+blob
    destination.write_bytes(result)
    print(destination.name,len(solid),'pixels',len(positions),'vertices',len(result),'bytes')

def main():
    root=Path(__file__).resolve().parents[2]
    if not (root/'assets').is_dir():root=Path.cwd()/'OptiCraft'
    atlas=json.loads((root/'assets/atlases/blocks_main.atlas.json').read_text())
    image=Image.open(root/'assets/texture/texture_atlas.png').convert('RGBA')
    import sys
    dest=Path(sys.argv[1]) if len(sys.argv)>1 else root/'assets/items'
    dest.mkdir(parents=True,exist_ok=True)
    for material in ('wooden','stone','iron','diamond','gold'):
        for tool in ('sword','shovel'):
            key=f'tool_{material}_{tool}';filename=f'held_{material}_{tool}.glb'
            s=atlas['sprites'][key];x,y,w,h=(s[k] for k in ('x','y','w','h'))
            emit(image.crop((x,y,x+w,y+h)),dest/filename)
if __name__=='__main__':main()
