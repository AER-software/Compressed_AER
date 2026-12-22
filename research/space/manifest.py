# manifest.py SCRATCH_DIR > data/manifest.csv
import re,glob,os,hashlib,csv,sys
S=sys.argv[1]+'/'; urls={}
for l in open(S+'data/urls.txt'):
    k,u=l.split(); urls[u.rsplit('/',1)[1]]=(k,u)
shp={r[0]:r for r in csv.reader(open(S+'raw/shapes.csv'))}
w=csv.writer(sys.stdout,lineterminator='\n')
w.writerow('product_id,file,url,bytes,sha256,instrument,group,sequence,samples,lines,bands,stored_bits,byte_order,flight_mode,provenance'.split(','))
for p in sorted(glob.glob(S+'data/m*/*/*')+glob.glob(S+'data/crism/*/*')):
    if '.' not in os.path.basename(p): continue
    b=os.path.basename(p); st=b.rsplit('.',1)[0]; k,u=urls[b]; d=open(p,'rb').read(); r=shp[st]
    lb=d if not (b.endswith('.DAT') or k=='crism' and b.endswith('.img')) else open([q for q in glob.glob(p.rsplit('.',1)[0]+'.*') if q.lower().endswith('.lbl')][0],'rb').read()
    t=lb[:60000].decode('latin1').replace('\r','\n'); q=re.search(r'GROUP\s*= IMAGE_PARMS',t); ti=t[q.start():] if q else t
    g=lambda n:(re.findall(r'^\s*(?:\w+:)?%s\s*=\s*"?([^"\n]*)'%n,t,re.M) or [''])[0].strip()
    w.writerow([g('PRODUCT_ID') or st,b,u,len(d),hashlib.sha256(d).hexdigest(),k,g('PLANET_DAY_NUMBER') and 'sol '+g('PLANET_DAY_NUMBER') or g('OBSERVATION_ID') or g('START_TIME')[:10],g('SEQUENCE_ID'),r[1],r[2],r[3],r[4],'big' if k!='mastcam' else 'bytes',((re.findall(r'INST_CMPRS_NAME\s*=\s*"?([^"\n]*)',ti) or [''])[0].strip() or g('COMPRESSION_TYPE') or g('INST_CMPRS_MODE')),
     {'mastcam':'losslessly returned; 8-bit companded before compression','mer':'returned as labelled; 8-bit products are table-companded from 12-bit','crism':'label: uncompressed samples'}[k]])
