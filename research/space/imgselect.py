# imgselect.py : S6 on images. Run in research/space.
import csv,collections
fam=lambda n:'Mastcam 8b' if '_XXXX' in n else 'CRISM 12b' if n[:2]=='ms' else 'MER 12b' if n[:2] in('1n','2p') else 'MER 8b'
d=collections.defaultdict(dict); t=collections.defaultdict(lambda:[0,0.,0.])
for r in csv.reader(open('results/images-ours.csv')):
    n,raw,b,g,p,m,e,c,bps,x,y=r
    if 'strips' in e or g=='interleaved' or 'ref' in g or g=='none': continue
    d[n].setdefault((p,m,e),int(c))
tot=collections.defaultdict(lambda:[0,0,0,0]); 
pick={'Mastcam 8b':'med','MER 8b':'med','MER 12b':'med','CRISM 12b':'interband P=1 O=13 column'}
for n,v in d.items():
    f=fam(n); o=min(v.values()); med=v[('med','wrap','golomb+ctx+bias')] if ('med','wrap','golomb+ctx+bias') in v else v[('med','wrap','golomb+ctx+bias+run')]
    ib=[c for k,c in v.items() if k[0].startswith('interband')]; g=med if pick[f]=='med' else [c for k,c in v.items() if k[0]==pick[f]][0]
    z=tot[f]; z[0]+=o; z[1]+=med; z[2]+=min(ib); z[3]+=g
print('family,exhaustive_ours,forced MED (inter-band off),best inter-band per scene,fixed rule by family,rule regret %')
for f,z in tot.items(): print(f,*z,'%.2f'%(100*(z[3]/z[0]-1)),sep=',')
