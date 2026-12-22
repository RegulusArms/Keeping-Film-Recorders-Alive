#!/usr/bin/env python3
"""Decode a scsilog capture, or an lfrprint/lfrgui --trace file, into LFR protocol terms.

usage: decode_scsilog.py capture.txt [--raw] [--max-lines N]
Prints one line per SCSI command: time, pid, command meaning, data summary. With --raw the
hex of every data transfer is shown. Unknown variables / unexpected shapes are flagged with ??.
"""
import re, sys, struct

VARS_W = {  # film-recorder mode writes (variable id -> name)
 0x00:'BeginBlock',0x03:'Resolution(0=2K,1=4K,2=8K,3=16K)',0x04:'FilmType',0x05:'Accept',
 0x06:'StartExposure',0x07:'Mirror',0x08:'ColourPass(0R,1G,2B,3W)',0x09:'EndPass',0x0C:'SkipFrames',
 0x1F:'SelectVarToRead',0x20:'RasterFormat(1=RLE)',0x21:'ExpTime',0x28:'LUT',0x29:'BalanceR',
 0x2A:'BalanceG',0x2B:'BalanceB',0x50:'DPM/ErrWord',0x51:'DPM/Size',0x52:'DPM',0x53:'DPM/RasterReq',
 0x54:'DPM',0x55:'DPM',0x56:'DPM',0x5D:'ServerVersion',0x60:'ServerType',0xF9:'SrvPhase',
 0xFB:'SrvDownload',0xFD:'CommTestA',0xFE:'CommTestTime',0xFF:'CommTestB',
}
VARS_R = {0x00:'Status(1 OK,2,3,-1)',0x01:'ErrWord1',0x02:'ErrWord2',0x04:'Status(0x50=busy)',
 0x22:'CapabilityBits',0x23:'Repetitions',0x24:'ModelCode',0x25:'RLE/LUTcapable',0x27:'FaultFlag',
 0x5D:'ServerVersionString',0x5F:'Var5F',0x60:'ServerType',0xFE:'CommTestTime'}
MODE = {1:{1:'ENTER film-recorder mode',2:'ENTER server mode',3:'ENTER comm-test mode'},
        2:{0:'LEAVE mode'},3:{0:'RELEASE'}}

line_re = re.compile(r'^\[\s*(\d+) ms p(\d+)\] (.*)$')
hex_re  = re.compile(r'^\s+[0-9a-f]{6} ((?:[0-9a-f]{2} )+)')

def parse(path):
    """yield dict per DeviceIoControl SCSI command: t,pid,cdb,data_out,data_in,status,ok"""
    cur=None; section=None
    for ln in open(path, encoding='latin-1'):
        ln=ln.rstrip('\n')
        m=line_re.match(ln)
        if m:
            t,pid,rest=int(m.group(1)),int(m.group(2)),m.group(3)
            if rest.startswith('DeviceIoControl') and ('0x4d004' in rest or '0x4d014' in rest or '0x9090e080' in rest):
                if cur: yield cur
                cur={'t':t,'pid':pid,'cdb':None,'out':bytearray(),'in':bytearray(),'ok':None,'status':0,'hdr':''}
                section=None
            elif rest.strip().startswith('->') and cur:
                cur['ok']=('OK' in rest) or ('PENDING' in rest and 'completed' in rest)
                continue
                cur['ok']='OK' in rest
            elif rest.startswith(('CreateFile','CloseHandle','===','LoadLibrary')) and cur:
                yield cur; cur=None; section=None
                if rest.startswith('CreateFile') or rest.startswith('==='):
                    yield {'event':rest,'t':t,'pid':pid}
            elif rest.startswith('CreateFile') or rest.startswith('==='):
                yield {'event':rest,'t':t,'pid':pid}
            continue
        if not cur: continue
        s=ln.strip()
        if s.startswith('SPT before'):
            cur['hdr']=s
        elif s.startswith('SPT after'):
            mm=re.search(r'ScsiStatus=([0-9a-f]+)',s); cur['status']=int(mm.group(1),16) if mm else 0
            ms=re.search(r'SrbStatus=([0-9a-f]+)',s)
            if ms: cur['srb']=int(ms.group(1),16); cur['ok']=(cur['srb']==1)
        elif s.startswith('CDB:'):
            if cur['cdb'] is None: cur['cdb']=bytes.fromhex(s[4:].replace(' ',''))
        elif s.startswith('DATA OUT'): section='out'
        elif s.startswith('DATA IN'): section='in'
        elif s.startswith('SENSE'): section=None
        else:
            hm=hex_re.match(ln)
            if hm and section: cur[section]+=bytes.fromhex(hm.group(1).replace(' ',''))
    if cur: yield cur

def be32(b): return struct.unpack('>I',b)[0] if len(b)==4 else None

def describe(c, raw):
    cdb=c['cdb']; out=c['out']; inn=c['in']
    op=cdb[0]; ln=(cdb[3]<<8)|cdb[4]; cc=cdb[5]
    flag='' if c['ok'] and c['status']==0 else f' !! ok={c["ok"]} srb={c.get("srb")} scsi={c["status"]:#x}'
    if op==0x00: return 'TEST UNIT READY'+flag
    if op==0x12:
        payload=inn[5:] if len(inn)>=5 else b''
        hdr=inn[:5].hex(' ') if inn else '-'
        kind={0x00:'read selected var',0x40:'identity',0x80:'free space',0xC0:'calcomp'}.get(cc,f'cc={cc:#x}??')
        if ln==5: return f'INQUIRY len5 ({kind}) -> hdr {hdr} payload_len={inn[4] if len(inn)>4 else "?"}'+flag
        if cc==0x40: return f'INQUIRY identity -> "{payload.decode("latin-1")}"'+flag
        if cc==0x80:
            v=be32(payload) if len(payload)==4 else None
            return f'INQUIRY free space -> {v if v is not None else payload.hex(" ")}'+flag
        v=be32(payload) if len(payload)==4 else None
        return f'INQUIRY read var -> {len(payload)} bytes: '+(f'{v} ({v:#x})' if v is not None else payload.hex(' '))+flag
    if op==0x0A:
        if cc==0x80:
            if ln==0: return 'MODE msg preamble (zero-length)'
            if len(out)==5:
                t,v=out[0],be32(out[1:5]); return f'MODE type {t} value {v}: {MODE.get(t,{}).get(v,"??")}'+flag
            return f'MODE msg ?? {out.hex(" ")}'+flag
        if cc==0x40:
            return f'RASTER block {ln} bytes'+(': '+out[:48].hex(' ')+('...' if len(out)>48 else '') if raw or len(out)<=48 else f' (first i16 {struct.unpack(">h",out[:2])[0] if len(out)>=2 else "?"})')+flag
        if cc==0x00:
            if len(out)>=5:
                var=out[0]; v=be32(out[1:5])
                name=VARS_W.get(var,'??')
                extra=''
                if var==0x28 and len(out)>5:
                    lut=out[1:]; n=struct.unpack('>H',lut[:2])[0]
                    vals=struct.unpack('>%dH'%((len(lut)-2)//2),lut[2:2+((len(lut)-2)//2)*2])
                    return f'SET var 0x28 LUT: count={n} entries={len(vals)} values[0,32,64,128,192,255]={[vals[i] for i in (0,32,64,128,192,255) if i<len(vals)]}'+flag
                elif len(out)>5: extra=f' +{len(out)-5} bytes'+(': '+out[5:].hex(' ') if raw else '')
                if var==0x1F: name=f'SelectVarToRead -> {v:#x} {VARS_R.get(v,"??")}'; return f'SET {name}'+flag
                return f'SET var {var:#04x} {name} = {v} ({v:#x}){extra}'+flag
            return f'WRITE cc=00 {ln} bytes ?? {out.hex(" ")}'+flag
        return f'WRITE cc={cc:#x}?? len={ln} {out[:32].hex(" ")}'+flag
    return f'CDB ?? {cdb.hex(" ")}'+flag

def main():
    args=sys.argv[1:]; raw='--raw' in args
    maxl=None
    if '--max-lines' in args: maxl=int(args[args.index('--max-lines')+1])
    path=[a for a in args if not a.startswith('--') and not a.isdigit()][0]
    n=0; stats={}
    for c in parse(path):
        if 'event' in c:
            print(f'[{c["t"]:8d} p{c["pid"]}] {c["event"]}'); continue
        if c['cdb'] is None: continue
        d=describe(c, raw); key=d.split(' ->')[0].split(' =')[0][:40]; stats[key]=stats.get(key,0)+1
        n+=1
        if maxl is None or n<=maxl: print(f'[{c["t"]:8d} p{c["pid"]}] {d}')
    print(f'\n{n} SCSI commands. Histogram:')
    for k,v in sorted(stats.items(), key=lambda kv:-kv[1]): print(f'{v:6d}  {k}')

if __name__=='__main__': main()
