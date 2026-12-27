import json,sys
d=json.load(open(sys.argv[1]))
T=d['trips']; modes={0:'GPS 10 Hz binh thuong',1:'GPS 10 Hz nhieu da duong nang',2:'GPS 1 Hz'}
for m in (0,1,2):
    tr=[t for t in T if t['mode']==m]; km=sum(t['km'] for t in tr); f=sum(t['false'] for t in tr); c=sum(t['cascade'] for t in tr)
    dv=[t for t in tr if t['dev']>0]; det=[t for t in dv if t['detected']]; rj=[t for t in dv if t.get('rejoined')]
    ds=sorted(t['delay_s'] for t in det); dm=sorted(t['delay_m'] for t in det)
    q=lambda a,p: a[min(len(a)-1,int(p*(len(a)-1)+.5))] if a else 0
    print(f"{modes[m]:32s} {len(tr):3d} chuyen {km:6.0f} km | phat hien {len(det)}+nhap lai {len(rj)}/{len(dv)} | tre tv {q(ds,.5):.1f}s/{q(dm,.5):.0f}m p90 {q(ds,.9):.1f}s/{q(dm,.9):.0f}m max {q(ds,1):.0f}s/{q(dm,1):.0f}m | nham {f} ({100*f/km:.2f}/100km) keo {c} | nguon {sum(t['src_ok'] for t in tr)}/{len(tr)} | toi {sum(t['arrived'] for t in tr)}/{len(tr)}")
