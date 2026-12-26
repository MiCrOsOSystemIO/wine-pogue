#!/usr/bin/env python3
# Usage: gen-steam-ifaces.py <out.h> [folder with steamworks_sdk_* folders of Valve's public SDK headers]
# Writes the methods of every Steamworks interface version, in vtable order (the order of the "virtual" declarations;
# overloads get a _2 suffix), for dlls/steamclient.
import re,glob,os,sys
L=(sys.argv[2] if len(sys.argv)>2 else os.path.join(os.path.dirname(os.path.abspath(__file__)),'../build/src/proton-ge/lsteamclient'))+'/'
res={}

BIG={'uint64','int64','CSteamID','CGameID','SteamAPICall_t','SteamLeaderboard_t','SteamLeaderboardEntries_t','UGCHandle_t',
     'PublishedFileId_t','PublishedFileUpdateHandle_t','UGCFileWriteStreamHandle_t','UGCQueryHandle_t','UGCUpdateHandle_t',
     'SteamNetworkingMicroseconds','double','uint64_t','int64_t','SteamInventoryUpdateHandle_t','InputHandle_t',
     'InputActionSetHandle_t','InputDigitalActionHandle_t','InputAnalogActionHandle_t','ControllerHandle_t',
     'ControllerActionSetHandle_t','ControllerDigitalActionHandle_t','ControllerAnalogActionHandle_t','SteamItemInstanceID_t',
     'SteamNetworkingPOPID','RTime32x','PartyBeaconID_t','SteamTimelineEventHandle_t','TimelineEventHandle_t',
     'FriendsGroupID_t_','ClientUnifiedMessageHandle','HTTPCookieContainerHandle_','HHTMLBrowser_'}
HIDDEN={'CSteamID','CGameID','SteamIPAddress_t','SteamNetworkingIPAddr','SteamNetworkingIdentity'}
def argbytes(ret,params):
    """bytes of the stack arguments of a 32-bit thiscall: 8 for 64-bit values, 4 for the rest, +4 for a returned class"""
    n=0
    ps=[];d=0;cur=''
    for ch in params:
        if ch in '(<': d+=1
        if ch in ')>': d-=1
        if ch==',' and d==0: ps.append(cur); cur=''
        else: cur+=ch
    if cur.strip(): ps.append(cur)
    for p in ps:
        p=p.split('=')[0].strip()
        if not p or p=='void': continue
        if '*' in p or '&' in p: n+=4; continue
        toks=re.findall(r'[A-Za-z_]\w*',p)
        ty=[t for t in toks if t not in ('const','struct','enum','unsigned')]
        base=ty[:-1] if len(ty)>1 else ty
        n+=20 if base and base[-1]=='SteamIPAddress_t' else 8 if base and base[-1] in BIG else 4
    r=[t for t in re.findall(r'[A-Za-z_]\w*',ret) if t not in ('const','struct','virtual')]
    if '*' not in ret and '&' not in ret and r and r[-1] in HIDDEN: n+=4
    return n
def strip(s):
    return re.sub(r'//[^\n]*','',re.sub(r'/\*.*?\*/','',s,flags=re.S))
for d in sorted(glob.glob(L+'steamworks_sdk_*')):
    for f in sorted(glob.glob(d+'/*.h')):
        t=strip(open(f,errors='replace').read()); last=None
        for m in re.finditer(r'\bclass\s+(?:\w+\s+)?(I\w+)\s*(?::\s*[\w\s,]+)?\{|#define\s+\w*INTERFACE_VERSION\w*\s+"([^"]+)"',t):
            if m.group(1):
                depth=1; j=m.end()
                while depth and j<len(t):
                    depth+=(t[j]=='{')-(t[j]=='}'); j+=1
                flat=''; depth=0
                for ch in t[m.end():j]:
                    if ch=='{': depth+=1
                    elif ch=='}': depth-=1
                    elif depth==0: flat+=ch
                meths=[]
                for vm in re.finditer(r'\bvirtual\b([^;{]*?)\(',flat):
                    pre=vm.group(1).strip()
                    name=re.search(r'(~?\w+)\s*$',pre).group(1)
                    ret=pre[:len(pre)-len(name)].strip()
                    j2=vm.end(); d2=1
                    while d2 and j2<len(flat):
                        d2+=(flat[j2]=='(')-(flat[j2]==')'); j2+=1
                    meths.append((name,argbytes(ret,flat[vm.end():j2-1])))
                last=(m.group(1),meths)
            elif last and m.group(2) not in res:
                res[m.group(2)]=last
def msvc_order(r):
    """Visual C++ puts the overloads of a method together, at the place of the first, in the opposite order: the vtable
    of a Windows game has GetStat(float) before GetStat(int)"""
    base=lambda n: re.sub(r'_\d+$','',n)
    groups={}
    for n,b in r: groups.setdefault(base(n),[]).append((n,b))
    done=set(); o=[]
    for n,b in r:
        k=base(n)
        if k in done: continue
        done.add(k)
        o.extend(reversed(groups[k]))
    return o
out={}
for v,(c,ms) in res.items():
    seen={}; r=[]
    for n,b in ms:
        seen[n]=seen.get(n,0)+1
        r.append((n if seen[n]==1 else '%s_%d'%(n,seen[n]),b))
    out[(c,v)]=msvc_order(r)
def proton_tables():
    """What Proton's Windows side (lsteamclient/win*.c) says about every interface version a Windows game can ask for: the
    methods in vtable order (the authority: it was made from Valve's own files, with their #ifdefs, and has versions
    older than the SDK headers here) and the bytes of each one's arguments on 32-bit (DEFINE_THISCALL_WRAPPER counts this)"""
    tabs={}
    for f in sorted(glob.glob(L+'win*.c')):
        c=os.path.basename(f)[3:-2]
        if not c.startswith('ISteam'): continue
        t=open(f,errors='replace').read()
        sizes={}
        for m in re.finditer(r'DEFINE_THISCALL_WRAPPER\(win%s_(\w+?), (\d+)\)'%c,t): sizes[m.group(1)]=int(m.group(2))
        for m in re.finditer(r'__ASM_BLOCK_BEGIN\(win%s_(\w+)_vtables\)(.*?)__ASM_BLOCK_END'%c,t,re.S):
            v=m.group(1)
            names=re.findall(r'VTABLE_ADD_FUNC\(win%s_%s_(\w+)\)'%(c,re.escape(v)),m.group(2))
            if not names: continue
            tabs[(c,v)]=[(n,max(sizes.get('%s_%s'%(v,n),4)-4,0)) for n in names]
    return tabs
for key,r in proton_tables().items():
    if '-v' in sys.argv[3:]:   # where the headers here and Proton disagree on a method's argument bytes
        have=dict(out.get(key,[]))
        for n,b in r:
            if n in have and have[n]!=b: print('bytes differ',key,n,'headers',have[n],'proton',b)
    out[key]=r
with open(sys.argv[1],'w') as h:
    h.write("/* Generated by scripts/gen-steam-ifaces.py: the methods of every Steamworks interface version, in vtable order. */\n")
    for i,((c,v),n) in enumerate(sorted(out.items())):
        h.write('static const char *const m%d[] = { %s };\nstatic const unsigned char a%d[] = { %s };\n' % (i, ', '.join('"%s"'%x[0] for x in n), i, ', '.join(str(x[1]) for x in n) or '0'))
    h.write('static const struct iface_def { const char *cls, *version; const char *const *methods; const unsigned char *argbytes; unsigned int count; } iface_defs[] =\n{\n')
    for i,((c,v),n) in enumerate(sorted(out.items())):
        h.write('    { "%s", "%s", m%d, a%d, %d },\n' % (c,v,i,i,len(n)))
    h.write('};\n')
