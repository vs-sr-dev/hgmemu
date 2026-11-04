#!/usr/bin/env python3
"""uPD78C11 (87AD series) disassembler, written from the NEC uPD78C10A/11A/12A
datasheet instruction table (pages 21-33) and the 87AD series user's manual.

Usage:
  dis7810.py BIOS [--cart CART] [--linear START END] [--labels]

With no --linear, it traces code from the reset/interrupt vectors (and from the
cartridge entry 8001h when a cartridge is given), following jumps, calls, CALT
table entries and skips.
"""
import sys, argparse

R    = ['V', 'A', 'B', 'C', 'D', 'E', 'H', 'L']
R1   = ['EAH', 'EAL', 'B', 'C', 'D', 'E', 'H', 'L']
R2   = [None, 'A', 'B', 'C']
RP   = ['SP', 'B', 'D', 'H', 'EA']          # rp / rp2 (LXI)
RP1  = ['V', 'B', 'D', 'H', 'EA']           # PUSH/POP
RP3  = [None, 'B', 'D', 'H']
RPA  = [None, '(B)', '(D)', '(H)', '(D+)', '(H+)', '(D-)', '(H-)',
        None, None, None, '(D+%s)', '(H+A)', '(H+B)', '(H+EA)', '(H+%s)']
RPA3 = [None, None, '(D)', '(H)', '(D++)', '(H++)', None, None,
        None, None, None, '(D+%s)', '(H+A)', '(H+B)', '(H+EA)', '(H+%s)']
SR = {0: 'PA', 1: 'PB', 2: 'PC', 3: 'PD', 5: 'PF', 6: 'MKH', 7: 'MKL', 8: 'ANM',
      9: 'SMH', 10: 'SML', 11: 'EOM', 12: 'ETMM', 13: 'TMM', 16: 'MM', 17: 'MCC',
      18: 'MA', 19: 'MB', 20: 'MC', 23: 'MF', 24: 'TXB', 25: 'RXB', 26: 'TM0',
      27: 'TM1', 32: 'CR0', 33: 'CR1', 34: 'CR2', 35: 'CR3', 40: 'ZCM'}
SR_W = {k for k in SR if k not in (25, 32, 33, 34, 35)}
SR1  = {0, 1, 2, 3, 5, 6, 7, 8, 9, 11, 13, 25, 32, 33, 34, 35}
SR2  = {0, 1, 2, 3, 5, 6, 7, 8, 9, 11, 13}
IRF = ['NMI', 'FT0', 'FT1', 'F1', 'F2', 'FE0', 'FE1', 'FEIN', 'FAD', 'FSR', 'FST',
       'ER', 'OV', None, None, None, 'AN4', 'AN5', 'AN6', 'AN7', 'SB']
FLAG = {2: 'CY', 3: 'HC', 4: 'Z'}

# 5-bit ALU op (bits 7..3 of the second byte) for register/memory/working forms
ALU_AR = {0x11: 'ANA', 0x12: 'XRA', 0x13: 'ORA', 0x14: 'ADDNC', 0x15: 'GTA',
          0x16: 'SUBNB', 0x17: 'LTA', 0x18: 'ADD', 0x19: 'ONA', 0x1A: 'ADC',
          0x1B: 'OFFA', 0x1C: 'SUB', 0x1D: 'NEA', 0x1E: 'SBB', 0x1F: 'EQA'}
# 4-bit immediate op (bits 6..3) for r,byte / sr2,byte forms; 0 is MVI
IMM = ['MVI', 'ANI', 'XRI', 'ORI', 'ADINC', 'GTI', 'SUINB', 'LTI',
       'ADI', 'ONI', 'ACI', 'OFFI', 'SUI', 'NEI', 'SBI', 'EQI']
# A,byte one-byte opcodes
IMM_A = {0x07: 'ANI', 0x16: 'XRI', 0x17: 'ORI', 0x26: 'ADINC', 0x27: 'GTI',
         0x36: 'SUINB', 0x37: 'LTI', 0x46: 'ADI', 0x47: 'ONI', 0x56: 'ACI',
         0x57: 'OFFI', 0x66: 'SUI', 0x67: 'NEI', 0x76: 'SBI', 0x77: 'EQI'}
IMM_W = {0x05: 'ANIW', 0x15: 'ORIW', 0x25: 'GTIW', 0x35: 'LTIW', 0x45: 'ONIW',
         0x55: 'OFFIW', 0x65: 'NEIW', 0x75: 'EQIW'}
# 16-bit EA,rp3 ops (prefix 74, second byte = op<<3 | 1<<2 | rp3)
D16 = {0x11: 'DAN', 0x12: 'DXR', 0x13: 'DOR', 0x14: 'DADDNC', 0x15: 'DGT',
       0x16: 'DSUBNB', 0x17: 'DLT', 0x18: 'DADD', 0x19: 'DON', 0x1A: 'DADC',
       0x1B: 'DOFF', 0x1C: 'DSUB', 0x1D: 'DNE', 0x1E: 'DSBB', 0x1F: 'DEQ'}

# mnemonics whose execution may skip the next instruction
SKIPPERS = {'ADDNC', 'SUBNB', 'GTA', 'LTA', 'ONA', 'OFFA', 'NEA', 'EQA',
            'ADINC', 'SUINB', 'GTI', 'LTI', 'ONI', 'OFFI', 'NEI', 'EQI',
            'INR', 'DCR', 'INRW', 'DCRW', 'BIT', 'SK', 'SKN', 'SKIT', 'SKNIT',
            'DADDNC', 'DSUBNB', 'DGT', 'DLT', 'DON', 'DOFF', 'DNE', 'DEQ'}


class Insn:
    def __init__(self, addr, length, text, flow=None, target=None, mem=None):
        self.addr, self.len, self.text = addr, length, text
        self.flow = flow        # None, 'jmp', 'call', 'ret', 'ind' (indirect jump)
        self.target = target
        self.mem = mem          # absolute address referenced, if any
        m = text.split()[0] if text else ''
        base = m.rstrip('WX') if m not in ('MOV', 'MVIW', 'MVIX') else m
        self.skips = m in SKIPPERS or base in SKIPPERS


def h8(v):  return '%02Xh' % v if v >= 0xA0 else '%02Xh' % v
def h16(v): return '%04Xh' % v


def decode(mem, pc):
    """mem: callable addr->byte. Returns Insn."""
    b = lambda i: mem((pc + i) & 0xFFFF)
    w = lambda i: b(i) | (b(i + 1) << 8)
    op = b(0)

    def rpa_text(code, pos, table=RPA):
        t = table[code]
        if t is None:
            return None, 0
        if '%s' in t:
            return t % h8(b(pos)), 1
        return t, 0

    if op == 0x00: return Insn(pc, 1, 'NOP')
    if op == 0x01: return Insn(pc, 2, 'LDAW %s' % h8(b(1)))
    if op & 0xCF == 0x02: return Insn(pc, 1, 'INX %s' % RP[op >> 4])
    if op & 0xCF == 0x03: return Insn(pc, 1, 'DCX %s' % RP[op >> 4])
    if op & 0x8F == 0x04 and (op >> 4) <= 4:
        v = w(1)
        return Insn(pc, 3, 'LXI %s,%s' % (RP[op >> 4], h16(v)), mem=v)
    if op in IMM_W: return Insn(pc, 3, '%s %s,%s' % (IMM_W[op], h8(b(1)), h8(b(2))))
    if op in IMM_A: return Insn(pc, 2, '%s A,%s' % (IMM_A[op], h8(b(1))))
    if 0x08 <= op <= 0x0F: return Insn(pc, 1, 'MOV A,%s' % R1[op & 7])
    if op == 0x10: return Insn(pc, 1, 'EXA')
    if op == 0x11: return Insn(pc, 1, 'EXX')
    if 0x18 <= op <= 0x1F: return Insn(pc, 1, 'MOV %s,A' % R1[op & 7])
    if op == 0x20: return Insn(pc, 2, 'INRW %s' % h8(b(1)))
    if op == 0x30: return Insn(pc, 2, 'DCRW %s' % h8(b(1)))
    if op == 0x21: return Insn(pc, 1, 'JB', flow='ind')
    if op == 0x31: return Insn(pc, 1, 'BLOCK')
    if op & 0x78 == 0x28 or op & 0x78 == 0x38:   # LDAX/STAX: A3 0 1 x 1 A2A1A0
        code = ((op >> 4) & 8) | (op & 7)
        t, extra = rpa_text(code, 1)
        if t:
            return Insn(pc, 1 + extra, '%s %s' % ('STAX' if op & 0x10 else 'LDAX', t))
    if op == 0x40:
        v = w(1); return Insn(pc, 3, 'CALL %s' % h16(v), flow='call', target=v)
    if op in (0x41, 0x42, 0x43): return Insn(pc, 1, 'INR %s' % R2[op & 3])
    if op in (0x51, 0x52, 0x53): return Insn(pc, 1, 'DCR %s' % R2[op & 3])
    if op in (0x49, 0x4A, 0x4B):
        return Insn(pc, 2, 'MVIX %s,%s' % (RPA[op & 3], h8(b(1))))
    if op in (0x4E, 0x4F):
        d = ((op & 1) << 8) | b(1)
        if d & 0x100: d -= 0x200
        t = (pc + 2 + d) & 0xFFFF
        return Insn(pc, 2, 'JRE %s' % h16(t), flow='jmp', target=t)
    if op == 0x50: return Insn(pc, 1, 'EXH')
    if op == 0x54:
        v = w(1); return Insn(pc, 3, 'JMP %s' % h16(v), flow='jmp', target=v)
    if 0x58 <= op <= 0x5F: return Insn(pc, 2, 'BIT %d,%s' % (op & 7, h8(b(1))))
    if op == 0x61: return Insn(pc, 1, 'DAA')
    if op == 0x62: return Insn(pc, 1, 'RETI', flow='ret')
    if op == 0x63: return Insn(pc, 2, 'STAW %s' % h8(b(1)))
    if 0x68 <= op <= 0x6F: return Insn(pc, 2, 'MVI %s,%s' % (R[op & 7], h8(b(1))))
    if op == 0x71: return Insn(pc, 3, 'MVIW %s,%s' % (h8(b(1)), h8(b(2))))
    if op == 0x72: return Insn(pc, 1, 'SOFTI', flow='call', target=0x0060)
    if 0x78 <= op <= 0x7F:
        t = 0x0800 | ((op & 7) << 8) | b(1)
        return Insn(pc, 2, 'CALF %s' % h16(t), flow='call', target=t)
    if 0x80 <= op <= 0x9F:
        ta = 0x80 + 2 * (op & 0x1F)
        t = mem(ta) | (mem(ta + 1) << 8)
        return Insn(pc, 1, 'CALT %s ; ->%s' % (h16(ta), h16(t)), flow='call', target=t)
    if 0xA0 <= op <= 0xA4: return Insn(pc, 1, 'POP %s' % RP1[op & 7])
    if 0xB0 <= op <= 0xB4: return Insn(pc, 1, 'PUSH %s' % RP1[op & 7])
    if 0xA5 <= op <= 0xA7: return Insn(pc, 1, 'DMOV EA,%s' % RP3[op & 3])
    if 0xB5 <= op <= 0xB7: return Insn(pc, 1, 'DMOV %s,EA' % RP3[op & 3])
    if op == 0xA8: return Insn(pc, 1, 'INX EA')
    if op == 0xA9: return Insn(pc, 1, 'DCX EA')
    if op == 0xAA: return Insn(pc, 1, 'EI')
    if op == 0xBA: return Insn(pc, 1, 'DI')
    if op == 0xB8: return Insn(pc, 1, 'RET', flow='ret')
    if op == 0xB9: return Insn(pc, 1, 'RETS', flow='ret')
    if op >= 0xC0:
        d = op & 0x3F
        if d & 0x20: d -= 0x40
        t = (pc + 1 + d) & 0xFFFF
        return Insn(pc, 1, 'JR %s' % h16(t), flow='jmp', target=t)

    b1 = b(1)
    if op == 0x48:
        if b1 in (0x01, 0x02, 0x03): return Insn(pc, 2, 'SLRC %s' % R2[b1 & 3])
        if b1 in (0x05, 0x06, 0x07): return Insn(pc, 2, 'SLLC %s' % R2[b1 & 3])
        if b1 in (0x0A, 0x0B, 0x0C): return Insn(pc, 2, 'SK %s' % FLAG[b1 & 7])
        if b1 in (0x1A, 0x1B, 0x1C): return Insn(pc, 2, 'SKN %s' % FLAG[b1 & 7])
        if b1 in (0x21, 0x22, 0x23): return Insn(pc, 2, 'SLR %s' % R2[b1 & 3])
        if b1 in (0x25, 0x26, 0x27): return Insn(pc, 2, 'SLL %s' % R2[b1 & 3])
        if b1 == 0x28: return Insn(pc, 2, 'JEA', flow='ind')
        if b1 == 0x29: return Insn(pc, 2, 'CALB', flow='call')
        if b1 == 0x2A: return Insn(pc, 2, 'CLC')
        if b1 == 0x2B: return Insn(pc, 2, 'STC')
        if b1 in (0x2D, 0x2E, 0x2F): return Insn(pc, 2, 'MUL %s' % R2[b1 & 3])
        if b1 in (0x31, 0x32, 0x33): return Insn(pc, 2, 'RLR %s' % R2[b1 & 3])
        if b1 in (0x35, 0x36, 0x37): return Insn(pc, 2, 'RLL %s' % R2[b1 & 3])
        if b1 == 0x38: return Insn(pc, 2, 'RLD')
        if b1 == 0x39: return Insn(pc, 2, 'RRD')
        if b1 == 0x3A: return Insn(pc, 2, 'NEGA')
        if b1 == 0x3B: return Insn(pc, 2, 'HLT')
        if b1 in (0x3D, 0x3E, 0x3F): return Insn(pc, 2, 'DIV %s' % R2[b1 & 3])
        if 0x40 <= b1 <= 0x54 and IRF[b1 - 0x40]: return Insn(pc, 2, 'SKIT %s' % IRF[b1 - 0x40])
        if 0x60 <= b1 <= 0x74 and IRF[b1 - 0x60]: return Insn(pc, 2, 'SKNIT %s' % IRF[b1 - 0x60])
        if b1 & 0xE0 == 0x80:
            t, extra = rpa_text(b1 & 15, 2, RPA3)
            if t: return Insn(pc, 2 + extra, '%s %s' % ('STEAX' if b1 & 0x10 else 'LDEAX', t))
        if b1 == 0xA0: return Insn(pc, 2, 'DSLR EA')
        if b1 == 0xA4: return Insn(pc, 2, 'DSLL EA')
        if b1 == 0xA8: return Insn(pc, 2, 'TABLE')
        if b1 == 0xB0: return Insn(pc, 2, 'DRLR EA')
        if b1 == 0xB4: return Insn(pc, 2, 'DRLL EA')
        if b1 == 0xBB: return Insn(pc, 2, 'STOP')
        if b1 == 0xC0: return Insn(pc, 2, 'DMOV EA,ECNT')
        if b1 == 0xC1: return Insn(pc, 2, 'DMOV EA,ECPT')
        if b1 == 0xD2: return Insn(pc, 2, 'DMOV ETM0,EA')
        if b1 == 0xD3: return Insn(pc, 2, 'DMOV ETM1,EA')
    elif op == 0x4C:
        if b1 >= 0xC0 and (b1 & 0x3F) in SR1: return Insn(pc, 2, 'MOV A,%s' % SR[b1 & 0x3F])
    elif op == 0x4D:
        if b1 >= 0xC0 and (b1 & 0x3F) in SR_W: return Insn(pc, 2, 'MOV %s,A' % SR[b1 & 0x3F])
    elif op == 0x60:
        o = b1 >> 3
        if b1 & 0x80:
            if o in ALU_AR: return Insn(pc, 2, '%s A,%s' % (ALU_AR[o], R[b1 & 7]))
        else:
            o |= 0x10
            if o in ALU_AR and o not in (0x19, 0x1B):
                return Insn(pc, 2, '%s %s,A' % (ALU_AR[o], R[b1 & 7]))
    elif op == 0x64:
        sr = ((b1 >> 4) & 8) | (b1 & 7)
        if sr in SR2:
            return Insn(pc, 3, '%s %s,%s' % (IMM[(b1 >> 3) & 15], SR[sr], h8(b(2))))
    elif op == 0x70:
        mw = {0x0E: 'SSPD', 0x0F: 'LSPD', 0x1E: 'SBCD', 0x1F: 'LBCD',
              0x2E: 'SDED', 0x2F: 'LDED', 0x3E: 'SHLD', 0x3F: 'LHLD'}
        if b1 in mw:
            v = w(2); return Insn(pc, 4, '%s %s' % (mw[b1], h16(v)), mem=v)
        if b1 in (0x41, 0x42, 0x43): return Insn(pc, 2, 'EADD EA,%s' % R2[b1 & 3])
        if b1 in (0x61, 0x62, 0x63): return Insn(pc, 2, 'ESUB EA,%s' % R2[b1 & 3])
        if 0x68 <= b1 <= 0x6F:
            v = w(2); return Insn(pc, 4, 'MOV %s,(%s)' % (R[b1 & 7], h16(v)), mem=v)
        if 0x78 <= b1 <= 0x7F:
            v = w(2); return Insn(pc, 4, 'MOV (%s),%s' % (h16(v), R[b1 & 7]), mem=v)
        if b1 & 0x80 and (b1 >> 3) in ALU_AR and b1 & 7:
            return Insn(pc, 2, '%sX %s' % (ALU_AR[b1 >> 3], RPA[b1 & 7]))
    elif op == 0x74:
        if not b1 & 0x80:
            o = (b1 >> 3) & 15
            if o: return Insn(pc, 3, '%s %s,%s' % (IMM[o], R[b1 & 7], h8(b(2))))
        else:
            o = b1 >> 3
            if b1 & 7 == 0 and o in ALU_AR:
                return Insn(pc, 3, '%sW %s' % (ALU_AR[o], h8(b(2))))
            if b1 & 4 and b1 & 3 and o in D16:
                return Insn(pc, 2, '%s EA,%s' % (D16[o], RP3[b1 & 3]))
    return Insn(pc, 1, 'DB %s' % h8(op))


class Image:
    def __init__(self, bios, cart):
        self.bios, self.cart = bios, cart

    def __call__(self, a):
        if a < 0x1000:
            return self.bios[a]
        if self.cart and a >= 0x8000:
            off = (a - 0x8000) % len(self.cart)
            return self.cart[off]
        return 0xFF

    def has(self, a):
        return a < 0x1000 or (self.cart is not None and 0x8000 <= a < 0xFF00)


def trace(img, entries):
    code = {}
    todo = list(entries)
    calls = set(entries)
    while todo:
        pc = todo.pop()
        while img.has(pc) and pc not in code:
            ins = decode(img, pc)
            code[pc] = ins
            nxt = (pc + ins.len) & 0xFFFF
            if ins.target is not None and img.has(ins.target):
                todo.append(ins.target)
                if ins.flow == 'call':
                    calls.add(ins.target)
            if ins.skips or ins.text.startswith('MVI A') or ins.text.startswith('LXI H') \
                    or ins.text.startswith('MVI L'):
                if img.has(nxt):
                    n2 = decode(img, nxt)
                    todo.append((nxt + n2.len) & 0xFFFF)
            if ins.flow in ('jmp', 'ret', 'ind') or ins.text.startswith('DB'):
                break
            if ins.text == 'RETS':
                break
            pc = nxt
    return code, calls


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('bios')
    ap.add_argument('--cart')
    ap.add_argument('--linear', nargs=2)
    ap.add_argument('--entry', action='append', default=[])
    a = ap.parse_args()
    bios = open(a.bios, 'rb').read()
    cart = open(a.cart, 'rb').read() if a.cart else None
    img = Image(bios, cart)
    if a.linear:
        pc, end = int(a.linear[0], 16), int(a.linear[1], 16)
        while pc < end:
            ins = decode(img, pc)
            raw = ' '.join('%02X' % img((pc + i) & 0xFFFF) for i in range(ins.len))
            print('%04X  %-12s %s' % (pc, raw, ins.text))
            pc += ins.len
        return
    entries = [0x0000, 0x0004, 0x0008, 0x0010, 0x0018, 0x0020, 0x0028, 0x0060]
    if cart:
        entries.append(0x8001)
    entries += [int(e, 16) for e in a.entry]
    code, calls = trace(img, entries)
    last = None
    for pc in sorted(code):
        ins = code[pc]
        if last is not None and pc != last:
            print('        ; ---- gap %04X-%04X' % (last, pc - 1))
        if pc in calls:
            print('\nL%04X:' % pc)
        raw = ' '.join('%02X' % img((pc + i) & 0xFFFF) for i in range(ins.len))
        print('%04X  %-12s %s' % (pc, raw, ins.text))
        last = pc + ins.len


if __name__ == '__main__':
    main()
