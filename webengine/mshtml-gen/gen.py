#!/usr/bin/env python3
"""Writes the two halves of mshtml's bridge to the web engine from Wine's dlls/mshtml/nsiface.idl (Gecko's interfaces):
dlls/mshtml/nsproxy.c, the vtables whose functions call the page process, and mshtml-ops.js, what they are called there.
Functions that mshtml's own files write by hand (named nsIWhatever_Function_local) take the place of the calls.
Usage: gen.py WINE_SOURCE [ops.js]   (then a new patch for nsproxy.c: patches/wine/145x)"""
import collections, glob, json, os, re, sys

if len(sys.argv) < 2: sys.exit(__doc__)
D = os.path.join(sys.argv[1], 'dlls/mshtml')
OPS = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../mshtml-ops.js')

def load():
    t=open(D+'/nsiface.idl').read(); t=re.sub(r'/\*.*?\*/',' ',t,flags=re.S); t=re.sub(r'//[^\n]*','',t)
    ifs=collections.OrderedDict()
    for m in re.finditer(r'\[([^\]]*)\]\s*interface\s+(\w+)\s*:\s*(\w+)\s*\{(.*?)\n\}',t,re.S):
        u=re.search(r'uuid\(([^)]*)\)',m[1]); uuid=u[1] if u else None; ms=[]
        for s in re.sub(r'enum\s*\w*\s*\{[^}]*\}\s*;','',re.sub(r'cpp_quote\("[^\n]*\n','\n',m[4])).split(';'):
            s=' '.join(s.split())
            if not s: continue
            mm=re.match(r'(.*?)\b(\w+)\s*\((.*)\)$',s)
            if not mm: continue
            ret=re.sub(r'\[.*?\]','',mm[1]).strip(); ret=ret.replace('__stdcall','').strip()
            ps=[]
            a=mm[3].strip()
            if a and a!='void':
                for p in a.split(','):
                    p=re.sub(r'\[[^\]]*\]','',p).strip(); q=re.match(r'(.*?[\s\*])(\w+)(\[\])?$',p); ps.append(('?','x') if not q else (q[1].replace(' *','*').replace('* ','*').strip(),q[2]))
            ms.append((mm[2],ret,ps,'thiscall' in s))
        ifs[m[2]]=dict(base=m[3],uuid=uuid,ms=ms)
    return ifs
def used():
    s=''.join(open(f,errors='replace').read() for f in glob.glob(D+'/*.[ch]') if 'nsproxy' not in f and 'nsengine' not in f)
    return set(re.findall(r'\b((?:nsI|moz)\w+?)_([A-Z]\w*)\s*\(',s)), s
DOM=lambda n: n.startswith('nsIDOM') and n not in('nsIDOMWindowUtils','nsIDOMParser','nsIDOMEventListener','nsIDOMMediaQueryListListener') or n in('nsISelection','mozIDOMWindow','mozIDOMWindowProxy')
ifs=load()
LOCAL={('nsIDOMNode','GetMshtmlNode'),('nsIDOMNode','SetMshtmlNode'),('nsIDOMEventTarget','AddEventListener'),('nsIDOMEventTarget','RemoveEventListener')}
IN={'const nsAString*':'S','bool':'b','int32_t':'i','uint32_t':'i','UINT32':'i','uint8_t':'i','uint16_t':'i','int16_t':'i','float':'d','double':'d','uint64_t':'l','nsIVariant*':'v','JSContext*':'x'}
OUT={'nsAString*':'s','bool*':'B','int32_t*':'N','uint32_t*':'N','uint16_t*':'H','int16_t*':'H','float*':'F','double*':'D','uint64_t*':'L','DOMTimeStamp*':'L'}
EXTRA=['nsIContent','nsIDocument','nsIGlobalObject','nsINode']
SHELL='''nsIWebBrowser nsIBaseWindow nsIWebBrowserSetup nsIWebNavigation nsIWebBrowserFocus nsIScrollable nsIInterfaceRequestor nsIDocShell nsIWebProgress
nsIRequest nsILoadGroup nsIRequestObserver nsIStreamListener nsIProgressEventSink nsIChannelEventSink nsIEditingSession nsICommandManager nsIWebBrowserPrint nsIClipboardCommands
nsIContentViewer nsIDOMWindowUtils nsIDocShellLoadInfo nsIContentUtils nsIFactory nsIIOService nsIServiceManager nsIComponentManager nsIComponentRegistrar nsIPrefBranch
nsICategoryManager nsIVariant nsIWritableVariant nsICommandParams nsIDOMParser nsIControllerContext nsIController nsIEditor nsIHTMLEditor nsIPrintSettings nsIXMLHttpRequest
nsIParser nsIInputStream nsISeekableStream nsIAtom nsIPrincipal nsIScriptObjectPrincipal nsIObjectLoadingContent nsIPluginInstance'''.split()
SHELL=[n for n in SHELL if n in ifs]
HAND=set()
for f in ('nsshell.c','nsbridge.c','nsxhr.c','nsview.c','nsprint.c'):
    try: HAND|=set(re.findall(r'\b((?:nsI|moz)\w+?)_(\w+)_local\(',open(D+'/'+f).read()))
    except FileNotFoundError: pass
names=[n for n in ifs if DOM(n) and n not in SHELL]+['nsIContent','nsIDocument','nsIGlobalObject']+SHELL
SUP=set(re.findall(r'typedef nsISupports (\w+);',open(D+'/nsiface.idl').read()))|{'nsISupports'}
def ctype(t): return {'bool':'cpp_bool','bool*':'cpp_bool*','int32_t':'LONG','int32_t*':'LONG*'}.get(t,t.replace('int32_t','LONG') if t.startswith('int32') else t.replace('uint32_t','UINT32').replace('uint16_t','UINT16').replace('uint8_t','UINT8').replace('uint64_t','UINT64').replace('int64_t','INT64').replace('int16_t','INT16').replace('bool','cpp_bool'))
def sig(ps):
    r='';iid=None
    for t,_ in ps:
        if t in IN: r+=IN[t]
        elif t in OUT: r+=OUT[t]
        elif re.match(r'(const )?\w+\*\*$',t):
            b=t.replace('const ','')[:-2]
            if b in SUP: iid='nsISupports'
            elif b in ifs and (DOM(b)): iid=b
            else: return None
            r+='O'
        elif re.match(r'\w+\*$',t) and (t[:-1] in SUP or DOM(t[:-1])) and 'Listener' not in t: r+='o'
        else: return None
    return r,iid
ops=[]; c=[]; mdefs={}; locs=set()
for n in names+['nsIDocShellTreeItem','nsIAudioChannelAgentCallback']:
    if n not in ifs: continue
    for m,ret,ps,tc in ifs[n]['ms']:
        if (n,m) in LOCAL or (n,m) in HAND: assert (n,m) in HAND,(n,m); locs.add(f'{n}_{m}_local'); mdefs[n,m]=f'{n}_{m}_local'; continue
        if m.startswith('Get') and len(ps)==1 and ps[0][0]=='const nsAString*': kind=[('nsAString*','a')]
        elif m.startswith('Set') and len(ps)==1 and ps[0][0]=='nsAString*': kind=[('const nsAString*','a')]
        else: kind=ps
        s=sig(kind) if n not in SHELL and n not in('nsIDocShellTreeItem','nsIAudioChannelAgentCallback') and (ret=='nsresult' or m=='InitEvent') else None
        if s is None: mdefs[n,m]='(void*)&ns_unimplemented'; continue
        op=len(ops); ops.append((n,m,s[0])); f=f'{n}_{m}_proxy'; mdefs[n,m]=f
        args=''.join(f', {ctype(t)} a{k}' for k,(t,_) in enumerate(ps)); call=''.join(f', a{k}' for k in range(len(ps)))
        iid=f'&IID_{s[1]}' if s[1] else 'NULL'
        if m=='InitEvent': c.append(f'static void THISCALL_NS {f}({n} *iface{args})\n{{ ns_call(iface, {op}, "{s[0]}", {iid}{call}); }}\n')
        else: c.append(f'static nsresult NSAPI {f}({n} *iface{args})\n{{ return ns_call(iface, {op}, "{s[0]}", {iid}{call}); }}\n')
def chain(n):
    r=[]
    while n!='nsISupports': r.insert(0,n); n=ifs[n]['base']
    return r
vt=[]; tab=[]
for n in names:
    if n not in ifs: continue
    vt.append(f'static const {n}Vtbl {n}_vtbl = {{\n    .QueryInterface = (void*)nsproxy_QueryInterface, .AddRef = (void*)nsproxy_AddRef, .Release = (void*)nsproxy_Release,\n'+''.join(f'    .{m} = '+('(void*)'+mdefs[b,m] if not mdefs[b,m].startswith('(') else mdefs[b,m])+',\n' for b in chain(n) for m,*_ in ifs[b]['ms'] if (b,m) in mdefs and m!='ItemType')+'};\n')
    tab.append(n)
# class name in the renderer -> the most derived interfaces
R='nsIInterfaceRequestor'
E=['nsIDOMHTMLElement','nsIDOMElementCSSInlineStyle']; H=lambda x:[f'nsIDOMHTML{x}Element']+E
C={'Unknown':[],'Node':['nsIDOMNode'],'Element':['nsIDOMElement'],'SVGElement':['nsIDOMSVGElement'],'HTMLElement':E,'Attr':['nsIDOMAttr'],'Text':['nsIDOMText'],'CDATASection':['nsIDOMText'],'Comment':['nsIDOMComment'],
'ProcessingInstruction':['nsIDOMNode'],'DocumentType':['nsIDOMDocumentType'],'DocumentFragment':['nsIDOMDocumentFragment'],'XMLDocument':['nsIDOMDocument','nsIDocument'],'HTMLDocument':['nsIDOMHTMLDocument','nsIDocument'],
'Window':['nsIDOMWindow','mozIDOMWindow','nsIGlobalObject','nsIScriptObjectPrincipal',R],'Frame':['nsIDOMWindow','mozIDOMWindowProxy',R],
'DocShell':['nsIDocShell','nsIWebNavigation','nsIWebProgress','nsILoadGroup','nsIRequestObserver','nsIProgressEventSink','nsIChannelEventSink','nsIEditingSession','nsICommandManager','nsIWebBrowserPrint','nsIClipboardCommands','nsIContentViewer','nsIDOMWindowUtils',R],
'WebBrowser':['nsIWebBrowser','nsIBaseWindow','nsIWebBrowserSetup','nsIWebNavigation','nsIWebBrowserFocus','nsIScrollable',R],
'Services':['nsIServiceManager','nsIComponentManager','nsIComponentRegistrar','nsIPrefBranch','nsICategoryManager','nsIFactory','nsIIOService','nsIContentUtils'],
'StreamListener':['nsIStreamListener'],'LoadInfo':['nsIDocShellLoadInfo'],'Variant':['nsIWritableVariant'],'CommandParams':['nsICommandParams'],'Editor':['nsIEditor','nsIHTMLEditor'],'EditorController':['nsIControllerContext','nsIController'],'PrintSettings':['nsIPrintSettings'],'DOMParser':['nsIDOMParser'],'XMLHttpRequest':['nsIXMLHttpRequest','nsIDOMEventTarget'],'Parser':['nsIParser'],'MemoryStream':['nsIInputStream','nsISeekableStream'],'Atom':['nsIAtom'],'Principal':['nsIScriptObjectPrincipal'],'PluginInstance':['nsIPluginInstance'],

'Location':['nsIDOMLocation'],'CSSRule':['nsIDOMCSSRule'],'CSSStyleDeclaration':['nsIDOMCSSStyleDeclaration'],'CSSRuleList':['nsIDOMCSSRuleList'],'CSSStyleSheet':['nsIDOMCSSStyleSheet'],'StyleSheetList':['nsIDOMStyleSheetList'],
'MediaQueryList':['nsIDOMMediaQueryList'],'NodeList':['nsIDOMNodeList'],'HTMLCollection':['nsIDOMHTMLCollection','nsIDOMNodeList'],'HTMLOptionsCollection':['nsIDOMHTMLOptionsCollection','nsIDOMHTMLCollection'],'NamedNodeMap':['nsIDOMMozNamedAttrMap'],
'DOMRect':['nsIDOMClientRect'],'DOMRectList':['nsIDOMClientRectList'],'DOMImplementation':['nsIDOMDOMImplementation'],'Range':['nsIDOMRange'],'Selection':['nsISelection'],'WindowCollection':['nsIDOMWindowCollection'],
'Event':['nsIDOMEvent'],'UIEvent':['nsIDOMUIEvent','nsIDOMEvent'],'MouseEvent':['nsIDOMMouseEvent','nsIDOMEvent'],'KeyboardEvent':['nsIDOMKeyEvent','nsIDOMEvent'],'ProgressEvent':['nsIDOMProgressEvent','nsIDOMEvent'],'CustomEvent':['nsIDOMCustomEvent','nsIDOMEvent']}
for x,j in {'Body':'Body','Form':'Form','Input':'Input','Option':'Option','Button':'Button','Select':'Select','TextArea':'TextArea','Script':'Script','Image':'Image','Anchor':'Anchor','Area':'Area','Link':'Link','Table':'Table','TableRow':'TableRow','TableCell':'TableCell','IFrame':'IFrame','Frame':'Frame','Object':'Object','Style':'Style','Head':'Head','Meta':'Meta'}.items():
    assert f'nsIDOMHTML{x}Element' in ifs,x
    C[f'HTML{j}Element']=H(x)+(['nsIObjectLoadingContent'] if x=='Object' else [])
NODES={'Node','Element','SVGElement','Attr','Text','CDATASection','Comment','ProcessingInstruction','DocumentType','DocumentFragment','XMLDocument','HTMLDocument'}|{k for k in C if k.startswith('HTML') and k.endswith('Element')}
def closure(l,k):
    r=[]
    if k in NODES or k in('Window','Frame'): l=l+['nsIDOMEventTarget']
    if k in NODES: l=l+['nsIContent']
    for i in l:
        for b in reversed(chain(i)):
            if b not in r and b in tab: r.append(b)
    return r
o='/* Generated from nsiface.idl by the Electron bridge\'s generator (dlls/mshtml/engine/gen.py): the vtables of the DOM objects\n * that live in the page\'s renderer. Do not edit. */\n\n#include <stdarg.h>\n\n#define COBJMACROS\n\n#include "windef.h"\n#include "winbase.h"\n#include "winuser.h"\n#include "ole2.h"\n\n#include "mshtml_private.h"\n#include "nsengine.h"\n\n'
def proto(x):
    a,b=re.match(r'(\w+?)_(\w+)_local',x).groups(); ps=[p for m,r,p,_ in ifs[a]['ms'] if m==b][0]
    cc='__thiscall' if b=='GetPrincipal' else 'NSAPI'
    return f'extern nsresult {cc} {x}('+', '.join(['void*']+[('void*' if t.endswith('*') or t in('nsCIDRef','nsIIDRef','nativeWindow') else ctype(t)) for t,_ in ps])+');\n'
o+=''.join(proto(x) for x in sorted(locs))+'\n'+'\n'.join(c)+'\n'+'\n'.join(vt)+'\n#define X(name) { &IID_##name, &name##_vtbl }\nconst struct nsproxy_iface nsproxy_ifaces[] = {\n'+''.join(f'    X({n}),\n' for n in tab)+'};\n#undef X\n\n'
def share(l,k):
    # an interface and those it extends are the same pointer, as with Gecko's objects
    cs=closure(l,k)
    return f'static const unsigned char share_{k}[] = {{ '+', '.join(str(cs.index(max([x for x in cs if b in chain(x)],key=lambda x:len(chain(x))))) for b in cs)+' };\n'
cl=[]
for k,l in C.items():
    o+=f'static const unsigned char cls_{k}[] = {{'+''.join(f'{tab.index(i)}, ' for i in closure(l,k))+'0xff};\n'+share(l,k)
o+='\nconst struct nsproxy_class nsproxy_classes[] = {\n'+''.join(f'    {{ "{k}", cls_{k}, share_{k}, {1 if k in NODES else 0} }},\n' for k in C)+'    { NULL }\n};\n'
assert len(tab)<255
open(D+'/nsproxy.c','w').write(o)
W='wine-pogue: generated by webengine/mshtml-gen/gen.py with nsproxy.c, do not edit'
open(OPS,'w').write('// '+W+'\n\'use strict\';\nexports.ops='+json.dumps([[n,m,s] for n,m,s in ops],separators=(',',':'))+';\nexports.classes='+json.dumps(list(C))+';\n')
print(len(ops),'ops',len(tab),'ifaces',len(C),'classes'); 
u,_=used(); print('used but not there:',[x for x in sorted(u) if x[0] in tab and mdefs.get(x,'').startswith('(')])
