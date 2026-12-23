# SPDX-License-Identifier: GPL-3.0-only
# Where the code of an R3000 program is: by its calls, branches, jump tables and the pointers to routines it keeps. An image: its words, where they are loaded, and where in it code can be
import struct,collections
class Image:
    def __init__(s,**k): s.__dict__.update(k)
def image(W,BASE,CODE_LO,CODE_END,seeds,more=(),say=print):
    END=BASE+4*len(W)
    def w(a): return W[(a-BASE)>>2]
    def inn(a): return CODE_LO<=a<CODE_END and not a&3
    def ind_(a): return BASE<=a<END and not a&3
    s16=lambda v:(v^0x8000)-0x8000
    SPECIAL_OK={0,2,3,4,6,7,8,9,12,13,16,17,18,19,24,25,26,27,32,33,34,35,36,37,38,39,42,43}
    def valid(v):
        op=v>>26
        if op==32 and not v>>21&31: return False
        if op==0: 
            f=v&63
            if f not in SPECIAL_OK: return False
            if f in(0,2,3) and v>>21&31: return False
            return True
        if op==1: return (v>>16&31) in(0,1,16,17)
        if op==16: return (v>>21&31) in(0,4) and not v&0x7ff or v==0x42000010
        if op==18: return True if v>>25&1 else (v>>21&31) in(0,2,4,6)
        return op in(2,3,4,5,6,7,8,9,10,11,12,13,14,15,32,33,34,35,36,37,38,40,41,42,43,46,50,58)
    def table(pc,rs,lo):
        # jr rs: lw rs,off(r) ; addu r,r,idx ; lui/addiu ; sltiu bound
        n=None;off=None;reg=None;base=None;hi={};k=pc-4
        lwpc=None
        while k>=max(lo,pc-4*24):
            v=w(k);op=v>>26;rd=v>>16&31
            if off is None and op==35 and rd==rs: off=s16(v&0xffff);reg=v>>21&31;lwpc=k
            elif off is not None:
                if op==9 and base is None and rd!=29 and not (v>>21&31)==0 and rd in hi_want(reg,k,lwpc): 
                    base=s16(v&0xffff);breg=v>>21&31
                if op==15 and base is None: 
                    base=0
                    return_hi=(v&0xffff)<<16; n2=bound(k,lo); return return_hi+off,n2
                if op==15 and base is not None: return ((v&0xffff)<<16)+base+off,bound(k,lo)
            k-=4
        return None,None
    def hi_want(reg,k,lwpc): return range(1,29)
    def bound(k,lo):
        for a in range(k+16,max(lo,k-48),-4):
            v=w(a)
            if v>>26 in(11,): return v&0xffff
            if v>>26==10: return v&0xffff
        return None
    seen={};funcs={};calls=collections.defaultdict(set);bad=[];ind=[];tabs={}
    def walk(f):
        todo=[f];mine=set()
        while todo:
            pc=todo.pop()
            while inn(pc) and pc not in mine:
                v=w(pc)
                if not valid(v): bad.append((f,pc,v)); return None
                mine.add(pc);op=v>>26;fn=v&63
                t=None
                if op in(4,5,6,7,1): 
                    t=pc+4+(s16(v&0xffff)<<2); mine.add(pc+4); 
                    if op==1 and (v>>16&31)>=16: calls[t].add(pc)
                    else: todo.append(t)
                    if op==4 and (v>>21&31)==(v>>16&31): break
                    pc+=8;continue
                if op==2: 
                    t=(pc&0xf0000000)|(v&0x3ffffff)<<2; mine.add(pc+4); todo.append(t); break
                if op==3: 
                    t=(pc&0xf0000000)|(v&0x3ffffff)<<2; calls[t].add(pc); mine.add(pc+4); pc+=8; continue
                if op==0 and fn==13: break
                if op==0 and fn==9: ind.append(('call',pc)); mine.add(pc+4); pc+=8; continue
                if op==0 and fn==8:
                    mine.add(pc+4); rs=v>>21&31
                    if rs!=31:
                        b,n=table(pc,rs,f)
                        if b and ind_(b):
                            n=n or 512; ts=[]
                            for i in range(n):
                                if not ind_(b+4*i): break
                                x=w(b+4*i)
                                if not inn(x) or abs(x-pc)>0x10000: break
                                ts.append(x)
                            tabs[pc]=(b,n,len(ts)); todo+=ts
                            if not ts: ind.append(('jr?',pc))
                        else: ind.append(('jr',pc))
                    break
                pc+=4
        return mine
    def run(starts):
        todo=list(starts)
        while todo:
            f=todo.pop()
            if f in funcs or not inn(f): continue
            m=walk(f)
            if m is None: funcs[f]=None; continue
            funcs[f]=m
            for t in list(calls):
                if t not in funcs: todo.append(t)
    def word(a): return W[(a-BASE)>>2]
    def discover():
        run(seeds); good={f for f in funcs if funcs[f]}; cov=set().union(*[funcs[f] for f in good]); say('direct: %d functions, %d instructions, bad %d'%(len(good),len(cov),len(bad)))
        r=0
        while True:
            r+=1
            # pointers: words in the image, and lui/addiu pairs in the code
            ptr=set()
            for i,v in enumerate(W):
                a=BASE+4*i
                if a not in cov and inn(v) and v not in cov: ptr.add(v)
            for v in more:
                if inn(v) and v not in cov: ptr.add(v)
            hi={}
            for a in sorted(cov):
                v=w(a);op=v>>26
                if op==15: hi[v>>16&31]=(v&0xffff)<<16
                elif op in(9,13) and (v>>21&31) in hi:
                    x=(hi[v>>21&31]+s16(v&0xffff))&0xffffffff
                    if inn(x) and x not in cov: ptr.add(x)
            new=[]
            lim=max(cov,default=CODE_END)+0x4000; lowc=min(cov,default=CODE_LO)
            for p in sorted(ptr):
                if not(lowc-0x4000<=p<=lim): continue
                # a function: valid code for its first 8 words, ending before in a jr ra + slot or padding
                if all(inn(p+4*k) and valid(w(p+4*k)) for k in range(6)) and w(p)!=0:
                    prev=[w(p-4*k) for k in(1,2,3) if inn(p-4*k)]
                    if (len(prev)>1 and (prev[1]==0x03e00008 or (prev[0]==0 and (prev[1]==0 or prev[2]==0x03e00008)) or prev[1]>>26==2 or (prev[1]>>26==0 and prev[1]&63==8))) or w(p)>>16==0x27bd: new.append(p)
            b=len(cov); run(new); good={f for f in funcs if funcs[f]}; cov=set().union(*[funcs[f] for f in good])
            say('round %d: %d candidates, %d functions, %d instructions'%(r,len(new),len(good),len(cov)))
            if len(cov)==b or r>12: break
        for turn in range(40):
            a=CODE_LO;new=[]
            while a<CODE_END-8:
                if a not in cov and w(a)!=0:
                    if a==CODE_LO or a-8 in cov or w(a-8)==0x03e00008 or w(a-4)==0: new.append(a)
                    while a<CODE_END-8 and a not in cov and w(a)!=0x03e00008: a+=4
                    a+=8
                else: a+=4
            new=[x for x in new if x not in funcs]; b=len(cov); run(new); good={f for f in funcs if funcs[f]}; cov=set().union(*[funcs[f] for f in good])
            if len(cov)==b: break
        say('with the gaps: %d functions, %d instructions'%(len(good),len(cov)))
        return funcs,tabs,calls,cov
    funcs,tabs,calls,cov=discover()
    return Image(w=w,word=word,s16=s16,funcs=funcs,tabs=tabs,calls=calls,cov=cov,CODE_LO=CODE_LO,CODE_END=CODE_END,BASE=BASE,END=END,inn=inn,W=W,seeds=set(seeds))
