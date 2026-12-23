#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A PlayStation program and the pieces of code it loads later, translated to C++: recomp_mips.py CODE.json OUT
Every routine becomes a function over the CPU's registers, its blocks labels, its branches gotos. It is entered at the block c.pc
names and returns when control leaves it or time is up, c.pc saying where to go on: nothing is kept on the host's stack that is not
in the CPU's state too.
CODE.json: program (a file beside it), base, entry, code (from, to), waits, and overlays: file, count (of a table of sector and size
at its start), at (the address of each), also (routines nothing found points at, by the piece's number)."""
import sys, os, struct, bisect, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import find_mips
s16 = lambda v: (v ^ 0x8000) - 0x8000
OUT = sys.argv[2]; os.makedirs(OUT, exist_ok=True)
DIR = os.path.dirname(os.path.abspath(sys.argv[1])); CFG = json.load(open(sys.argv[1])); N = lambda v: int(v, 16)
HEAD = '// Generated from the player\'s own disc by tools/recomp_mips.py. Not for the repository.\n#include "mips.h"\n#include "native_decl.h"\n\n'
def write(n, t):
    p = os.path.join(OUT, n)
    if not os.path.exists(p) or open(p).read() != t: open(p, 'w').write(t)
# --- one instruction ---
R = lambda n: '0u' if n == 0 else 'r[%d]' % n
class Emit:
    def __init__(s): s.known = {}
    def val(s, n):
        if n == 0: return '0u'
        return '0x%xu' % s.known[n] if n in s.known else 'r[%d]' % n
    def addr(s, v):
        b = v >> 21 & 31; o = s16(v & 0xffff)
        if b == 0 or b in s.known:
            return '0x%xu' % ((s.known.get(b, 0) + o) & 0xffffffff), (s.known.get(b, 0) + o) & 0xffffffff
        return ('r[%d] + 0x%xu' % (b, o & 0xffffffff) if o else 'r[%d]' % b), None
    def set(s, n, e, k=None):
        if n == 0: return ''
        s.known.pop(n, None)
        if k is not None: s.known[n] = k & 0xffffffff; e = '0x%xu' % (k & 0xffffffff)
        return 'r[%d] = %s;' % (n, e)
    def op(s, a, v=None):
        v = w(a) if v is None else v
        op = v >> 26; rs = v >> 21 & 31; rt = v >> 16 & 31; rd = v >> 11 & 31; sh = v >> 6 & 31; fn = v & 63; im = s16(v & 0xffff); ui = v & 0xffff
        A, B = s.val(rs), s.val(rt); ka = 0 if rs == 0 else s.known.get(rs); kb = 0 if rt == 0 else s.known.get(rt); both = ka is not None and kb is not None
        if v == 0: return ''
        if op == 0:
            if fn == 0: return s.set(rd, '%s << %d' % (B, sh), None if kb is None else kb << sh)
            if fn == 2: return s.set(rd, '%s >> %d' % (B, sh), None if kb is None else kb >> sh)
            if fn == 3: return s.set(rd, '(uint32_t)((int32_t)%s >> %d)' % (B, sh))
            if fn == 4: return s.set(rd, '%s << (%s & 31)' % (B, A))
            if fn == 6: return s.set(rd, '%s >> (%s & 31)' % (B, A))
            if fn == 7: return s.set(rd, '(uint32_t)((int32_t)%s >> (%s & 31))' % (B, A))
            if fn == 16: return s.set(rd, 'c.hi')
            if fn == 17: return 'c.hi = %s;' % A
            if fn == 18: return s.set(rd, 'c.lo')
            if fn == 19: return 'c.lo = %s;' % A
            if fn == 24: return '{ const int64_t p = (int64_t)(int32_t)%s * (int32_t)%s; c.lo = (uint32_t)p; c.hi = (uint32_t)(p >> 32); }' % (A, B)
            if fn == 25: return '{ const uint64_t p = (uint64_t)%s * %s; c.lo = (uint32_t)p; c.hi = (uint32_t)(p >> 32); }' % (A, B)
            if fn == 26: return 'Div(c, %s, %s);' % (A, B)
            if fn == 27: return 'DivU(c, %s, %s);' % (A, B)
            if fn in (32, 33):
                if both: return s.set(rd, '', ka + kb)
                return s.set(rd, A if B == '0u' else B if A == '0u' else '%s + %s' % (A, B))
            if fn in (34, 35): return s.set(rd, '%s - %s' % (A, B))
            if fn == 36: return s.set(rd, '%s & %s' % (A, B))
            if fn == 37:
                if both: return s.set(rd, '', ka | kb)
                return s.set(rd, A if B == '0u' else B if A == '0u' else '%s | %s' % (A, B))
            if fn == 38: return s.set(rd, '%s ^ %s' % (A, B))
            if fn == 39: return s.set(rd, '~(%s | %s)' % (A, B))
            if fn == 42: return s.set(rd, '(int32_t)%s < (int32_t)%s' % (A, B))
            if fn == 43: return s.set(rd, '%s < %s' % (A, B))
        if op in (8, 9):
            if ka is not None: return s.set(rt, '', ka + im)
            return s.set(rt, '%s + 0x%xu' % (A, im & 0xffffffff))
        if op == 10: return s.set(rt, '(int32_t)%s < %d' % (A, im))
        if op == 11: return s.set(rt, '%s < 0x%xu' % (A, im & 0xffffffff))
        if op == 12: return s.set(rt, '%s & 0x%xu' % (A, ui))
        if op == 13: return s.set(rt, '%s | 0x%xu' % (A, ui), None if ka is None else ka | ui)
        if op == 14: return s.set(rt, '%s ^ 0x%xu' % (A, ui))
        if op == 15: return s.set(rt, '', ui << 16)
        if op in (32, 33, 35, 36, 37):
            e, k = s.addr(v); f = {32: '(uint32_t)(int32_t)(int8_t)R8', 33: '(uint32_t)(int32_t)(int16_t)R16', 35: 'R32', 36: 'R8', 37: 'R16'}[op]
            io = s.kind(k); f = f.replace('R', io[0], 1) if io[0] != 'R' and op in (35, 36, 37) else f.replace(')R', ')' + io[0]) if io[0] != 'R' else f
            x = '%s(c, %s)' % (f, e)
            return s.set(rt, x) if rt else '(void)%s;' % x
        if op in (40, 41, 43):
            e, k = s.addr(v); io = s.kind(k)
            return '%s%d(c, %s, %s);' % (io[1], {40: 8, 41: 16, 43: 32}[op], e, B)
        if op in (34, 38):
            e, k = s.addr(v); return s.set(rt, '%s(c, %s, %s)' % ('LoadLeft' if op == 34 else 'LoadRight', e, 'r[%d]' % rt))
        if op in (42, 46):
            e, k = s.addr(v); return '%s(c, %s, %s);' % ('StoreLeft' if op == 42 else 'StoreRight', e, B)
        if op == 16:
            if rs == 0: return s.set(rt, 'c.cop0[%d]' % rd)
            if rs == 4: return 'SetCop0(c, %d, %s);' % (rd, B)
            if v == 0x42000010: return 'Rfe(c);'
        if op == 18:
            if v >> 25 & 1: return 'Gte(c, 0x%xu);' % v
            return s.set(rt, 'GteRead(c, %d)' % (rd + (32 if rs == 2 else 0))) if rs in (0, 2) else 'GteWrite(c, %d, %s);' % (rd + (32 if rs == 6 else 0), B)
        if op == 50: return 'GteWrite(c, %d, R32(c, %s));' % (rt, s.addr(v)[0])
        if op == 58: return 'W32(c, %s, GteRead(c, %d));' % (s.addr(v)[0], rt)
        raise Exception('%08x at %08x' % (v, a))
    def kind(s, k): # a known address: the work RAM or the scratch pad, straight; the chips by the bus
        if k is None: return 'R', 'W'
        p = k & 0x1fffffff
        return ('M', 'N') if p < 0x200000 else ('S', 'T') if 0x1f800000 <= p < 0x1f800400 else ('I', 'O')
LOADS = {32, 33, 34, 35, 36, 37, 38}
def reads(v):
    op = v >> 26; rs = v >> 21 & 31; rt = v >> 16 & 31; fn = v & 63
    if op == 0: return {rt} if fn in (0, 2, 3) else {rs, rt}
    if op in (4, 5, 40, 41, 42, 43, 46): return {rs, rt}
    if op in (2, 3, 15): return set()
    if op in (16, 18): return {rt}
    return {rs}

def translate(F, PRE, STATIC, WAITS, other): # F: an image found (find_mips.image); other: the name of a routine elsewhere, or None
    global w
    w = F.w; funcs, tabs, calls, cov = F.funcs, F.tabs, F.calls, F.cov; HI = F.CODE_END
    # --- where the blocks start ---
    BR = (1, 4, 5, 6, 7)
    def flow(a):
        v = w(a); op = v >> 26; fn = v & 63
        if op in BR: return 'b', a + 4 + (s16(v & 0xffff) << 2) & 0xffffffff
        if op == 2: return 'j', (a & 0xf0000000) | (v & 0x3ffffff) << 2
        if op == 3: return 'jal', (a & 0xf0000000) | (v & 0x3ffffff) << 2
        if op == 0 and fn == 8: return 'jr', None
        if op == 0 and fn == 9: return 'jalr', None
        if op == 0 and fn in (12, 13): return 'sys', None
        if op == 16: return 'cop0', None
        return None, None
    starts = set(); leaders = set(); slots = set(); back = set()
    jals = set(calls)
    for a in sorted(cov):
        k, t = flow(a)
        if k in ('b', 'j', 'jal', 'jr', 'jalr'):
            slots.add(a + 4)
            if a + 8 in cov: leaders.add(a + 8)
            if t is not None:
                leaders.add(t)
                if t <= a and k != 'jal': back.add(t)
        elif k in ('sys', 'cop0'): leaders.add(a + 4)
    for pc, (b, n, m) in tabs.items():
        for i in range(m): leaders.add(F.word(b + 4 * i))
    for f in funcs:
        if funcs[f]: leaders.add(f)
    leaders |= WAITS
    leaders &= cov
    # routines: what is called, and what is pointed at and is not inside another
    inside = set()
    for f in sorted(funcs):
        if not funcs[f]: continue
        if f in jals or f in F.seeds or f not in inside: starts.add(f); inside |= {a for a in funcs[f] if a >= f}
    starts = sorted(starts)
    import bisect
    def owner(a): return starts[bisect.bisect_right(starts, a) - 1]
    def NAME(t): return PRE + '%08X' % owner(t) if t in cov else other(t)
    hazards = []
    def cond(e, v):
        op = v >> 26; A = e.val(v >> 21 & 31); rt = v >> 16 & 31
        if op == 4: return '1' if v >> 21 & 31 == rt else '%s == %s' % (A, e.val(rt))
        if op == 5: return '%s != %s' % (A, e.val(rt))
        if op == 6: return '(int32_t)%s <= 0' % A
        if op == 7: return '(int32_t)%s > 0' % A
        return '(int32_t)%s %s 0' % (A, '>=' if rt & 1 else '<')
    table = []; marks = []
    def emit(f, end, o):
        addrs = [a for a in range(f, end, 4) if a in cov]
        if not addrs: return
        lead = [a for a in addrs if a in leaders and not (a in slots and a - 4 in cov and a not in realtargets)]
        if f not in lead: lead = [f] + lead
        lead = sorted(set(lead)); L = set(lead)
        for a in lead: table.append((a, f))
        o.append('%svoid %s%08X(Cpu &c) {' % (STATIC, PRE, f)); o.append('    uint32_t *const r = c.r;'); o.append('    switch (c.pc) {')
        for a in lead: o.append('    case 0x%X: goto L_%08X;' % (a, a))
        o.append('    default: NotHere(c, 0x%X);' % f); o.append('    }')
        def go(t): return 'goto L_%08X;' % t if t in L else '{ c.pc = 0x%X; return; }' % t
        for i, a in enumerate(lead):
            stop = lead[i + 1] if i + 1 < len(lead) else end
            e = Emit(); n = 0; body = []; pc = a; done = False; prev = None
            while pc < stop and pc in cov or pc == a:
                v = w(pc); k, t = flow(pc)
                if prev and prev[0] in reads(v) and prev[0]: hazards.append(pc)
                prev = (v >> 16 & 31,) if v >> 26 in LOADS else None
                n += 1
                if k in ('b', 'j', 'jal', 'jr', 'jalr'):
                    sv = w(pc + 4); n += 1; link = (v >> 26 == 1 and v >> 16 & 16) or k in ('jal', 'jalr')
                    ret = pc + 8
                    if k == 'b': body.append('const bool go = %s;' % cond(e, v))
                    if k in ('jr', 'jalr'): body.append('const uint32_t to = %s;' % e.val(v >> 21 & 31))
                    if link:
                        ln = 31 if k != 'jalr' else v >> 11 & 31; body.append(e.set(ln, '', ret))
                    x = e.op(pc + 4, sv)
                    if x: body.append(x)
                    body.append('c.cycles += %d;' % (n * 2)); n = 0
                    if k == 'b':
                        if link: body.append(('if (go) { CALL(0x%X, 0x%X, %s) }' % (t, ret, NAME(t))) if NAME(t) else 'if (go) { CALLR(0x%X, 0x%X) }' % (t, ret))
                        else: body.append('if (go) %s' % go(t))
                        body.append(go(ret) if ret in cov else '{ c.pc = 0x%X; return; }' % ret)
                    elif k == 'j': body.append(go(t))
                    elif k == 'jal':
                        if NAME(t): body.append('CALL(0x%X, 0x%X, %s)' % (t, ret, NAME(t)))
                        else: body.append('CALLR(0x%X, 0x%X)' % (t, ret))
                        body.append(go(ret) if ret in cov else '{ c.pc = 0x%X; return; }' % ret)
                    elif k == 'jalr':
                        body.append('CALLR(to, 0x%X)' % ret); body.append(go(ret))
                    else:
                        if pc in tabs:
                            b, cnt, m = tabs[pc]; ts = sorted({F.word(b + 4 * q) for q in range(m)})
                            body.append('switch (to) { %s }' % ' '.join('case 0x%X: goto L_%08X;' % (q, q) for q in ts if q in L))
                        body.append('c.pc = to; return;')
                    done = True; break
                if k == 'sys':
                    body.append('c.cycles += %d; c.pc = 0x%X; %s(c); return;' % (n * 2, pc, 'Syscall' if v & 63 == 12 else 'Break')); done = True; break
                x = e.op(pc)
                if x: body.append(x)
                pc += 4
                if k == 'cop0': body.append('c.cycles += %d; c.pc = 0x%X; return;' % (n * 2, pc)); done = True; break
            if not done:
                if n: body.append('c.cycles += %d;' % (n * 2))
                body.append(go(pc))
            chk = 'WAIT(0x%X)' % a if a in WAITS else 'BLOCK(0x%X)' % a if a in back or a == f else ''
            if chk: marks.append(chk[0] + ' %X' % a)
            o.append('    L_%08X: %s {' % (a, chk)); o += ['        ' + b for b in body if b]; o.append('    }')
        o.append('}')
    realtargets = set(funcs) | {t for a in cov for k, t in [flow(a)] if t is not None} | {F.word(b + 4 * i) for b, n, m in tabs.values() for i in range(m)} | WAITS
    files = []; o = []
    for i, f in enumerate(starts):
        emit(f, starts[i + 1] if i + 1 < len(starts) else HI, o)
        if len(o) > 14000 and not STATIC: files.append(o); o = []
    if o: files.append(o)
    table.sort(); F.starts = starts; F.owner = owner; F.PRE = PRE
    return files, starts, table, marks, hazards

raw = open(os.path.join(DIR, CFG['program']), 'rb').read()[2048:]
words = lambda b: struct.unpack('<%dI' % (len(b) // 4), b[:len(b) & ~3])
W = words(raw); BASE = N(CFG['base']); lo, hi = map(N, CFG['code']); WAITS = {N(x) for x in CFG.get('waits', [])}
quiet = lambda *a: None
# the pieces loaded later. Where the code of one starts and ends is not known: what is taken for code and is not is never entered
OV = []
if 'overlays' in CFG:
    C = CFG['overlays']; b = open(os.path.join(DIR, C['file']), 'rb').read(); T = struct.unpack_from('<%dI' % (2 * C['count']), b); at = [N(x) for x in C['at']]
    for i in range(C['count']): OV.append((i, at[i], words(b[T[2 * i] * 2048:][:(T[2 * i + 1] + 3) & ~3]), T[2 * i + 1]))
more = [x for o in OV for x in o[2]]
def target(v, a): return (a & 0xf0000000) | (v & 0x3ffffff) << 2
into = lambda ws, base, lo, hi: {t for i, v in enumerate(ws) if v >> 26 == 3 for t in [target(v, base + 4 * i)] if lo <= t < hi}
images = []
for i, base, ws, size in OV:
    end = base + 4 * len(ws); jr = [k for k, v in enumerate(ws) if v == 0x03e00008]
    if not jr: continue
    im = find_mips.image(ws, base, base + 4, base + 4 * min(len(ws), jr[-1] + 2), [], list(W) + list(ws), quiet)
    # (what the program calls in it, where that is a routine here)
    seeds = [t for t in into(W, BASE, base + 4, end) if t not in im.cov] + [N(x) for x in C.get('also', {}).get(str(i), [])]
    if seeds: im = find_mips.image(ws, base, base + 4, base + 4 * min(len(ws), jr[-1] + 2), seeds + [f for f in im.funcs if im.funcs[f]], list(W) + list(ws), quiet)
    images.append((i, im, size))
called = {t for i, im, z in images for t in im.calls if lo <= t < hi and any(p in im.cov for p in im.calls[t])}
main = find_mips.image(W, BASE, lo, hi, [N(CFG['entry'])] + sorted(called), more)
files, starts, table, marks, hz = translate(main, 'fn_', '', WAITS, lambda t: None)
for i, o in enumerate(files): write('native_%03d.cpp' % i, HEAD + '\n'.join(o) + '\n')
write('native_decl.h', '#pragma once\n' + ''.join('void fn_%08X(Cpu &c);\n' % f for f in starts))
total = len(main.cov); decl = ''; rows = ''; bad = len(hz); allmarks = marks
FNV = lambda ws: __import__('functools').reduce(lambda h, v: ((h ^ v) * 0x01000193) & 0xffffffff, ws, 0x811c9dc5)
for i, im, size in images:
    fs, st, tb, mk, hz = translate(im, 'o%02d_' % i, 'static ', set(), lambda t: 'fn_%08X' % main.owner(t) if t in main.cov else None)
    runs = []
    for a in sorted(im.cov):
        if runs and runs[-1][1] == a: runs[-1][1] = a + 4
        else: runs.append([a, a + 4])
    code = [im.w(a) for r in runs for a in range(r[0], r[1], 4)]
    write('overlay_%02d.cpp' % i, HEAD + ''.join('static void o%02d_%08X(Cpu &c);\n' % (i, f) for f in st) + '\n'.join('\n'.join(o) for o in fs)
          + '\nextern const NativeEntry kOverlay%02d[] = {\n' % i + ''.join('{0x%X, o%02d_%08X},\n' % (a, i, f) for a, f in tb) + '};\n'
          + 'extern const uint32_t kOverlay%02dCode[] = {%s};\n' % (i, ', '.join('0x%X, 0x%X' % tuple(r) for r in runs)))
    decl += 'extern const NativeEntry kOverlay%02d[]; extern const uint32_t kOverlay%02dCode[];\n' % (i, i)
    rows += '{%d, 0x%X, 0x%X, 0x%Xu, 0x%Xu, kOverlay%02d, %d, kOverlay%02dCode, %d},\n' % (i, im.BASE, size, im.W[0], FNV(code), i, len(tb), i, len(runs))
    allmarks += ['%s %d' % (m, i) for m in mk]; total += len(im.cov); bad += len(hz)
    print('piece %d at %X: %d routines, %d instructions of %d words' % (i, im.BASE, len(st), len(im.cov), len(im.W)))
write('native_table.cpp', HEAD + 'const NativeEntry kEntries[] = {\n' + ''.join('{0x%X, fn_%08X},\n' % x for x in table) + '};\nconst uint32_t kEntryCount = %d;\n' % len(table)
      + 'const uint32_t kCode[2] = {0x%X, 0x%X}; // the program\'s own\n' % (lo, hi) + decl + 'const NativeOverlay kOverlays[] = {\n' + rows + '{}};\nconst uint32_t kOverlayCount = %d;\n' % len(images))
write('marks.txt', '\n'.join(allmarks) + '\n')
print('%d routines, %d blocks, %d instructions in the program; %d instructions in all; %d reads of a register being loaded' % (len(starts), len(table), len(main.cov), total, bad))
