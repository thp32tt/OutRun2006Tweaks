#!/usr/bin/env python3
"""Decode RC5 field-only late sky receipts. No pixel/object attribution."""
from collections import Counter, defaultdict
from pathlib import Path
import argparse,json,re

CODES=('accepted','device_or_retired_receipt','shader_epoch','stock_transaction',
       'incomplete_rows','upload_superseded','normal_stamp_already_valid','pose_lock',
       'nonadjacent_or_owner_receipt','stock_rows_changed','semantic_owner','raw_matrix',
       'claim_unavailable_or_active')
API={1:'DrawPrimitive',2:'DrawIndexedPrimitive',3:'DrawPrimitiveUP',4:'DrawIndexedPrimitiveUP'}
BITS=('owner','ticket','source','prior_pair','adjacent','within_four','exact_immediate_entry','transferred_receipt')

def records(text,tag):
    out=defaultdict(list)
    for line in text.splitlines():
        if ' '+tag+' epoch=' not in line:continue
        fields={p.split('=',1)[0]:p.split('=',1)[1] for p in line.split() if '=' in p}
        try:k=(int(fields['tick']),int(fields['epoch']),int(fields['mode']),fields['build'])
        except (KeyError,ValueError):continue
        out[k].append(fields)
    return out

def tuples(s,width,hexpos):
    if not s:return []
    output=[]
    for item in s.split(';'):
        fields=item.split(',')
        if len(fields)!=width or any(not re.fullmatch('[0-9a-f]+' if n==hexpos else '[0-9]+',f) for n,f in enumerate(fields)):
            raise ValueError('malformed detail tuple')
        values=tuple(int(f,16 if n==hexpos else 10) for n,f in enumerate(fields))
        output.append(values)
    return output

def decode(game,host):
    starts=records(game,'sky_start')
    detail=records(game,'sky_gate')
    receipts=defaultdict(list)
    host_stamps=[]
    for l in host.splitlines():
        f=l.split('\t')
        if len(f)==3 and f[1]=='start':host_stamps.append(f[2])
        if len(f)!=14 or f[1]!='sky_receipt_v2':continue
        try:
            if (int(f[5]),int(f[6]),int(f[8]),int(f[9]),int(f[11]),int(f[12]),int(f[13]))==(1,1,2,1,0,1,0) and f[10] in ('projection-direct-r32-fast','projection-direct-safe') and int(f[7]):
                receipts[int(f[7])].append(int(f[0]))
        except ValueError:continue
    game_stamps={k[3] for k in starts}
    if len(host_stamps)!=1 or len(game_stamps)!=1 or not host_stamps[0].startswith(next(iter(game_stamps))):
        raise ValueError('one exact game/host build pair required')
    all_frames=Counter(int(f.get('published','0')) for a in starts.values() for f in a)
    counts={}; malformed=0; missing=0; detail_rows=0
    for k,group in starts.items():
        if len(group)!=1: malformed+=1;continue
        d=group[0]; mixed=d.get('rot')=='1' and d.get('flat')=='3'
        info=detail.get(k,[])
        if not info:
            if mixed:missing+=1
            continue
        if len(info)!=1:malformed+=1;continue
        f=info[0];detail_rows+=1;frame=int(d.get('published','0'))
        fresh=frame>0 and all_frames[frame]==1 and len(receipts[frame])==1 and -25<=receipts[frame][0]-k[0]<=500 and all(d.get(a)==b for a,b in {'pending':str(frame),'direct':'1','eligible':'1','hold':'0','defer':'0','bad':'0','single':'0','eyes':'3','restore':'1','failure':'0','hr':'00000000'}.items())
        try:
            gates=tuples(f['gates'],3,2);pairs=tuples(f['pairs'],3,2);unknowns=tuples(f['unknown'],4,-1)
            overflow=[int(x) for x in f['overflow'].split('/')]
            if len(gates)>8 or len(pairs)>4 or len(unknowns)>4 or len(overflow)!=3:raise ValueError('detail bounds exceeded')
            if any(word>0xffffffff or ((word>>24)&127)>=len(CODES) for _,_,word in gates):raise ValueError('invalid gate code')
            if any(word>0xffff for _,_,word in pairs) or any(api not in API for _,api,_,_ in unknowns):raise ValueError('invalid detail')
        except (KeyError,ValueError):malformed+=1;continue
        key=f"{k[2]}/{('mixed' if mixed else 'other')}/{('fresh' if fresh else 'unconfirmed')}"
        bucket=counts.setdefault(key,dict(rows=0,gates=Counter(),scope=Counter(),draw_gap=Counter(),vs_gap=Counter(),pair=Counter(),unknown=Counter(),unknown_relative_to_first_gate=Counter(),overflow=0))
        bucket['rows']+=1;bucket['overflow']+=sum(overflow)
        for source,draw,word in gates:
            code=(word>>24)&127;stage='R7' if word>>31 else 'R26'
            ident=stage+':'+CODES[code]
            bucket['gates'][ident]+=1
            if code:
                bucket['scope'][ident+':'+format(word&255,'02x')]+=1
                bucket['draw_gap'][ident+':'+str((word>>8)&255)]+=1
                bucket['vs_gap'][ident+':'+str((word>>16)&255)]+=1
        for began,ended,word in pairs:
            bucket['pair'][format(word,'04x')+('' if began==ended else ':draw_changed')]+=1
        for draw,api,kind,count in unknowns:
            bucket['unknown'][f'{API[api]}/topology{kind}/primitives{count}']+=1
            if gates:bucket['unknown_relative_to_first_gate'][str(draw-gates[0][1])]+=1
    return {'matched_detail_rows':detail_rows,'mixed_rows_without_detail':missing,'malformed_or_duplicate_records':malformed,
            'groups':counts,'interpretation':'Draw metadata does not prove visible sky/building pixels. Confirm in headset.'}

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('game',type=Path);p.add_argument('host',type=Path);a=p.parse_args()
    print(json.dumps(decode(a.game.read_text(errors='replace'),a.host.read_text(errors='replace')),indent=2,sort_keys=True))
