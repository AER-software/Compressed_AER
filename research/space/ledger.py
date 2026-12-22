# ledger.py : results/*.csv -> spacecraft-experiments.csv. Run in research/space.
import csv,collections
R='results/'; rd=lambda f:list(csv.reader(open(R+f)))
fam=lambda n:'mastcam8' if '_XXXX' in n else 'crism12' if n[:2]=='ms' else 'mer12' if n[:2] in('1n','2p') else 'mer8'
O=collections.defaultdict(dict); T={}
for r in rd('images-ours.csv'): O[r[0]]['|'.join(r[3:7])]=int(r[7]); T[(r[0],'|'.join(r[3:7]))]=(int(r[1]),float(r[9]),float(r[10]))
X=collections.defaultdict(dict)
for r in rd('images-base.csv'): X[r[0]][r[1]+'|'+r[2]]=int(r[3])
C=collections.defaultdict(dict)
for r in rd('images-cm.csv'): C[r[0][:-4]][r[2]]=int(r[3])
rows=[]; G={'mastcam8':'colour planes','mer8':'image','mer12':'image','crism12':'bands'}
def add(st,h,co,ct,a,b,v,ver='decoded and compared',spd=''):
    rows.append([f'E{len(rows)+1:03d}',st,h,ct,co,'not recorded in advance',a,b,f'{100*(b/a-1):+.2f}',spd,ver,v])
def img(st,h,ka,kb,v,fams=G,src=None):
    for f in fams:
        ns=[n for n in O if fam(n)==f]; ga=ka.replace('@',G[f]); gb=kb.replace('@',G[f])
        a=sum(O[n][ga] for n in ns); b=sum((src or O)[n][gb] for n in ns)
        s='' if src else '%.0f/%.0f'%tuple(sum(T[n,gb][0] for n in ns)/sum(T[n,gb][0]/T[n,gb][i] for n in ns) for i in(1,2))
        add(st,h,f'{f} n={len(ns)}','sample-exact',a,b,v if isinstance(v,str) else v[f],spd=s)
rb='|bounded|rice J=16'; M='@|med|wrap|'
img('S1','MED instead of previous sample','@|prev'+rb,'@|med'+rb,'keep')
img('S1','zigzag instead of bounded map','@|med'+rb,'@|med|zigzag|rice J=16','discard: bounded is never worse')
img('S1','block 64 instead of 16','@|med'+rb,'@|med|bounded|rice J=64','keep for size, not for loss containment')
m={'mastcam8':0}
img('S2','same-colour reference without moving samples','interleaved|med'+rb,'interleaved same-colour ref|med'+rb,'keep',m)
img('S2','split colour planes vs same-colour reference','interleaved same-colour ref|med'+rb,'colour planes|med'+rb,'discard as a transform: no gain over the reference',m)
img('S3','context selected k',M+'golomb',M+'golomb+ctx','keep only together with bias')
img('S3','bias correction',M+'golomb+ctx',M+'golomb+ctx+bias','keep')
img('S3','run mode',M+'golomb+ctx+bias',M+'golomb+ctx+bias+run','discard on natural images')
img('S4','5/3 wavelet + bit-plane coder vs LOCO',M+'golomb+ctx+bias','@|5/3|4 levels|bitplane AC','discard: within 1% of LOCO but slower; much worse on crism12')
img('S5','three previous planes in adaptive prediction (P=3 vs P=0)','@|interband P=0 O=13|bounded|golomb+ctx','@|interband P=3 O=13|bounded|golomb+ctx',{'mastcam8':'small gain','mer8':'no previous band: no-op','mer12':'no previous band: no-op','crism12':'discard P=3 neighbour sums'})
img('S5','one previous band, column sums, vs LOCO',M+'golomb+ctx+bias','bands|interband P=1 O=13 column|bounded|golomb+ctx','keep for pushbroom spectral data',{'crism12':0})
img('S5','mixer with image contexts vs LOCO',M+'golomb+ctx+bias','192',{'mastcam8':'keep as contexts','mer8':'keep as contexts','mer12':'discard: worse than LOCO','crism12':'keep as contexts'},src=C)
for r in csv.DictReader(open(R+'fileexact.csv')): X[r['file']].update(z=int(r['zstd19']),x=int(r['xz9e']),o=int(r['split_ours']))
for f in G:
    ns=[n for n in O if fam(n)==f]; add('S1-S5','header by xz + sample coder vs xz -9e on the whole file',f'{f} n={len(ns)}','file-exact',sum(X[n]['x'] for n in ns),sum(X[n]['o'] for n in ns),'keep for recognised image files','bytes summed from verified parts; no single container written')
def cm(f,m,h,v,co,ver='encode only'):
    d=collections.defaultdict(dict)
    for r in rd(f): d[r[0]][r[2]]=(int(r[3]),int(r[1]),float(r[4]),float(r[5]))
    n=[x for x in d if m in d[x]]; sp=lambda i:sum(d[x][m][1] for x in n)/1048576/sum(d[x][m][1]/1048576/d[x][m][i] for x in n)
    add('S6/CM',h,co+f' n={len(n)}','complete bytes',sum(d[x]['0'][0] for x in n),sum(d[x][m][0] for x in n),v,ver,'%.2f/%s'%(sp(2),'%.2f'%sp(3) if ver[0]=='d' else '-'))
for m,h,v in(('1','byte above','keep'),('2','column position','keep'),('4','field index','keep if COL is too costly'),('8','lane','covered by COL'),('16','value in the same field, previous row','keep: best single context'),('32','row key','keep'),('256','control: order 5','reference'),('512','control: sparse','reference'),('1024','control: word bigram','reference')): 
    cm('screen1.csv',m,h,v,'train 256 KiB') if any(r[2]==m for r in rd('screen1.csv')) else None
for f,c,dv in(('val1.csv','val 1 MiB','decoded and compared'),('val8.csv','val 8 MiB','decoded and compared')):
    cm(f,'2098','frozen COL+DELTA+KEY+SELECT','keep',c,dv); cm(f,'1792','control: three extra generic contexts','reference',c,dv)
cm('bins.csv','192','MED+RESID contexts on Mach-O binaries (stride 4, row 16)','promising; tiny sample','own binaries','decoded and compared'); cm('bins.csv','2098','frozen text set on Mach-O binaries','discard on binaries','own binaries','decoded and compared')
t={(r[0],r[4]):int(r[6]) for r in rd('transfer-val.csv')}
b=collections.defaultdict(list); [b[r[0]].append(int(r[7])) for r in rd('imagecoders-on-text.csv')]
for n in b: add('S1-S5',f'best image coder directly on text ({n}) vs xz -9e','val 1 MiB n=1','complete bytes',t[n,'0']-1,min(b[n]),'discard')
gate=rd('gate.csv')[1:]
for be in('zstd','xz'):
    g={r[2].split(' hit')[0].split(':')[0]:int(r[3]) for r in gate if r[0]==be and r[1]=='val'}; off=g['forced off']
    tv={}; [tv.__setitem__((r[0],r[4]),int(r[5 if be=='zstd' else 6])) for r in rd('transfer-val.csv')]
    tr=sum(tv[n,m] for n,m in rd('trial-val.csv'))
    for k,b,v in(('lanes: exhaustive choice of 7 modes',g['exhaustive'],'upper bound'),('lanes: forced on (mode 5)',g['forced on'],'discard'),('lanes: threshold on hit fraction',g['gate'],'discard: does not transfer'),('lanes: 64 KiB trial with zstd -3',tr,'keep if an LZ backend is used')): add('S6',f'{k}, backend {be}','val 1 MiB n=16','complete bytes',off,b,v)
import sys
w=csv.writer(open('spacecraft-experiments.csv','w'),lineterminator='\n'); w.writerow('id,stage,hypothesis,contract,corpus,predicted_bytes,baseline_bytes,measured_bytes,delta_pct,candidate_enc/dec_MiB_per_cpu_s,correctness,decision'.split(',')); w.writerows(rows)
for r in rows: print(*r[1:3],r[4],*r[6:],sep=' | ')
