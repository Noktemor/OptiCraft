from pathlib import Path
from hashlib import sha256
import argparse, collections, json, os, shutil, subprocess, tempfile, zipfile

args=argparse.ArgumentParser(description='Replay the exact Stage 135→136 recipe-data differential.')
args.add_argument('--archive',type=Path,required=True,help='exact Stage 135 source ZIP')
args.add_argument('--old',type=Path,required=True,help='old runtime assets directory')
args.add_argument('--new',type=Path,required=True,help='Stage 136 runtime assets directory')
args.add_argument('--fixture',type=Path,required=True,help='compiled recipe_catalog_delta test')
args.add_argument('--out',type=Path,required=True,help='directory for generated proof logs and tables')
options=args.parse_args()
proof=options.out.resolve()
proof.mkdir(parents=True,exist_ok=True)
baseline=options.archive.resolve()
assert sha256(baseline.read_bytes()).hexdigest()=='315224067823628f9f3f144f16aac502e1b3124f3023d18114003c2bbfc3475e'
old=options.old.resolve();new=options.new.resolve()
with zipfile.ZipFile(baseline) as z:
    b=next(n for n in z.namelist() if n.endswith('/assets/recipe.json'))
    assert z.read(b)==(old/'recipe.json').read_bytes()
    assert z.read(b[:-4]+'ocb')==(old/'recipe.ocb').read_bytes()
a,b=map(lambda p:json.loads((p/'recipe.json').read_text()),(old,new))
prior={r['name']:r for r in a['recipes']}; post={r['name']:r for r in b['recipes']}
assert len(prior)==len(a['recipes'])==691 and len(post)==len(b['recipes'])==676
assert a['tags']==b['tags']
assert list(post)==[k for k in prior if k in post]
fixed={
    'generated_iron_trapdoor':{'pattern':['II','II']},
    'generated_gold_trapdoor':{'pattern':['II','II']},
    'generated_copper_trapdoor':{'pattern':['II','II']},
    'hunter_bench':{'ingredients':[{'item':'Oak Planks','count':4},{'item':'Stick','count':2},{'item':'Leather','count':1}]},
    'brew_empty_flask':{'pattern':['gsg',' g '],'key':{'g':'Glass','s':'Stick'}}
}
lost=set(prior)-set(post)
assert lost=={'white_dye_from_oxeye'}|{k for k in prior if k.endswith('_mirrored')}
for k in post:
    assert post[k]==(prior[k]|fixed.get(k,{})), k
# Every replaced definition was unreachable under the old first-winner
# ordering for *all* matching grids, not merely for the samples below.
def precedes(earlier, later):
    return list(prior).index(earlier) < list(prior).index(later)

for metal in ('iron','gold','copper'):
    bars,trap=f'generated_{metal}_bars',f'generated_{metal}_trapdoor'
    assert precedes(bars,trap) and all(prior[bars][key]==prior[trap][key] for key in ('type','pattern','key'))
assert precedes('fletching_table','hunter_bench') and all(
    prior['fletching_table'][key]==prior['hunter_bench'][key] for key in ('type','ingredients'))
assert precedes('infusion_vessels','brew_empty_flask')
old_flask=prior['brew_empty_flask']
assert old_flask['type']=='shaped' and old_flask['key']=={'g':'Glass'}
assert collections.Counter(c for line in old_flask['pattern'] for c in line if c!=' ')=={'g':3}
assert prior['infusion_vessels']['type']=='shapeless' and prior['infusion_vessels']['ingredients']==[{'item':'Glass','count':3}]

for k in lost:
    if k=='white_dye_from_oxeye':
        assert prior[k]['ingredients']==prior['dye_from_oxeye_daisy']['ingredients']
        assert list(prior).index('dye_from_oxeye_daisy')<list(prior).index(k)
        continue
    parent=k.removesuffix('_mirrored')
    orig,dup=prior[parent],prior[k]
    assert list(prior).index(parent)<list(prior).index(k)
    assert orig['type']==dup['type']=='shaped' and orig['key']==dup['key'] and orig['output']==dup['output']
    w=max(map(len,orig['pattern']))
    assert [line.ljust(w)[::-1] for line in orig['pattern']]==[line.ljust(w) for line in dup['pattern']],k

fixture=options.fixture.resolve()
universe=proof/'grids.tsv'
def mirror(src,dst,packed):
    for f in src.rglob('*'):
        if not f.is_file() or f.suffix=='.ocb' and not packed:continue
        rel=f.relative_to(src);out=dst/rel;out.parent.mkdir(parents=True,exist_ok=True)
        if rel.as_posix() in {'recipe.json','recipe.ocb'}:
            if packed and f.suffix=='.json':out.write_text('intentionally invalid JSON: binary recipe parse required')
            else:shutil.copyfile(f,out)
            os.utime(out,(1800000000 if f.suffix=='.json' else 1900000000,)*2)
        else:out.symlink_to(f.resolve())
    if not packed:assert not any(dst.rglob('*.ocb'))

with tempfile.TemporaryDirectory(prefix='oc-recipe136-') as t:
    t=Path(t)
    for era,src in [('old',old),('new',new)]:
        for form in ['json','ocb']:
            d=t/(era+'-'+form);mirror(src,d/'assets',form=='ocb')
            commands=[]
            if era=='old' and form=='json':commands.append([fixture,'enumerate',universe])
            commands.append([fixture,'evaluate',universe,proof/f'{era}-{form}-results.tsv'])
            if era=='new':commands.append([fixture,'journal',d/'tmp-journal'])
            with (proof/f'{era}-{form}.log').open('w') as log:
                for command in commands:subprocess.run(command,cwd=d,stdout=log,check=True)
    with (proof/'new-default.log').open('w') as log:
        subprocess.run([fixture,'evaluate',universe,proof/'new-default-results.tsv'],cwd=new.parent,stdout=log,check=True)
for era in ('old','new'):
    assert (proof/f'{era}-json-results.tsv').read_bytes()==(proof/f'{era}-ocb-results.tsv').read_bytes()
assert (proof/'new-json-results.tsv').read_bytes()==(proof/'new-default-results.tsv').read_bytes()

oldr=(proof/'old-json-results.tsv').read_text().splitlines()
newr=(proof/'new-json-results.tsv').read_text().splitlines()
grids=universe.read_text().splitlines()
assert len(grids)==len(oldr)==len(newr)
new_hits=collections.Counter()
untouched_orig=0;unchanged_blank=0
for g,orig,post_result in zip(grids,oldr,newr):
    tag=g.split()[-1]
    if tag!='-':
        assert orig=='-\t0\t0' and post_result.split('\t')[0]==tag,(g,orig,post_result)
        assert int(post_result.split('\t')[-1])==({'brew_empty_flask':3}.get(tag,1))
        new_hits[tag]+=1
    else:
        assert orig==post_result,(g,orig,post_result)
        if orig.startswith('-\t'):unchanged_blank+=1
        else:untouched_orig+=1
assert new_hits=={'generated_iron_trapdoor':4,'generated_gold_trapdoor':4,'generated_copper_trapdoor':4,'hunter_bench':3780,'brew_empty_flask':2}
print('TOTAL',len(grids),'OLD NONEMPTY SAME',untouched_orig,'OLD EMPTY SAME',unchanged_blank,'ADDITIONS',dict(new_hits))
for f in (universe,proof/'old-json-results.tsv',proof/'new-json-results.tsv',proof/'new-ocb.log'):
 print(sha256(f.read_bytes()).hexdigest(),f.name)
