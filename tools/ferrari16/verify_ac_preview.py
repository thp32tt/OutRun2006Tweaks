"""Read the same canonical replacement input as Build. Emit only selector
CALL metadata, never executable bytes, decompiled source, or a file."""
from pathlib import Path
import sys
import struct

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_IMM, X86_OP_REG, X86_OP_MEM
from verify_original_player_callback_abi import extract_canonical_exe, fnv64, rel_target


def inspect(path):
    # extract_canonical_exe rejects SHA-256, machine layout, PE and range drift
    # before returning any slice. No disassembly runs before that succeeds.
    first, last = 0x46A560, 0x46C550
    source = extract_canonical_exe(path, first, last-first)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True

    def shape(insn):
        args = []
        for op in insn.operands:
            if op.type == X86_OP_REG:
                args.append(insn.reg_name(op.reg))
            elif op.type == X86_OP_MEM:
                args.append(f"mem{op.size}:{insn.reg_name(op.mem.base)}:{op.mem.disp:#x}")
            elif op.type == X86_OP_IMM and abs(op.imm) < 128:
                args.append(str(op.imm))
            else:
                args.append("imm")
        return insn.mnemonic + ":" + ",".join(args)

    for callback in (0x49f4d0,0x49f500):
        chunk=extract_canonical_exe(path,callback,16)
        metadata=[(hex(ins.address),ins.mnemonic,hex(ins.operands[0].imm)) for ins in md.disasm(chunk,callback)
                  if ins.mnemonic in ("jmp","call") and ins.operands[0].type==X86_OP_IMM]
        print("callback edge",hex(callback),metadata,hex(fnv64(chunk)))
    tables=extract_canonical_exe(path,0x5b0cb8,30*0x128)
    indices=extract_canonical_exe(path,0x5b2f68,30*4)
    for idx in range(30):
        record=idx*0x128
        if struct.unpack_from("<I",indices,idx*4)[0]!=0x5b0cb8+record:
            raise ValueError("canonical model table disagrees")
        bank,hood=struct.unpack_from("<II",tables,record)
        aux=struct.unpack_from("<I",tables,record+0x14)[0]
        print("model tags",idx,hex(bank>>16),hex(hood),hex(aux))
    print('default alt',struct.unpack("<i",extract_canonical_exe(path,0x64d198,4))[0])
    race=extract_canonical_exe(path,0x469600,0x9e9)
    for ins in md.disasm(race,0x469600):
        if any(o.type == X86_OP_MEM and o.mem.disp==0xe9c for o in ins.operands):
            print("fade operand",hex(ins.address),shape(ins))
    for start, stop, target in ((0x46C090, 0x46C140, 0x46A560),
                                (0x46C140, 0x46C550, 0x46AE70)):
        code = source[start-first:stop-first]
        inst = list(md.disasm(code, start))
        found = [i for i,x in enumerate(inst) if x.mnemonic == "call" and
                 x.size == 5 and x.operands[0].type == X86_OP_IMM and x.operands[0].imm == target]
        print("selector candidate", hex(start), [hex(inst[i].address) for i in found])
        for i in found:
            print("abi", hex(inst[i].address), [shape(x) for x in inst[i-6:i+3]])
            begin=inst[i-4].address
            end=inst[i+2].address+inst[i+2].size
            print("parent",hex(begin),hex(end),hex(fnv64(source[begin-first:end-first])))
    for start, stop, shadow in ((0x46A560, 0x46AE70, 0x46AC76),
                                (0x46AE70, 0x46BA20, 0x46B766)):
        for a,b in ((start, shadow), (shadow+5, stop)):
            print("selector fingerprint", hex(a), hex(b), hex(fnv64(source[a-first:b-first])))
        code = source[start-first:stop-first]
        insns = list(md.disasm(code, start))
        boundary = {i.address for i in insns if i.mnemonic == "call"}
        print("model", hex(start), "last linear instruction", hex(insns[-1].address),
              "return convention", [(hex(i.address), shape(i)) for i in insns if i.mnemonic=="ret"])
        for ins in insns:
            if any(o.type == X86_OP_MEM and o.mem.disp==0x64d198 for o in ins.operands):
                print("debug alt operand",hex(ins.address),shape(ins))
        for i in range(len(code)-4):
            if code[i] != 0xe8:
                continue
            t = rel_target(code, i, start)
            if t in (0x4052B0, 0x4052C0, 0x49A650, 0x422550, 0x422740):
                print("edge", hex(start+i), hex(t), "decoded", start+i in boundary)


if __name__ == "__main__":
    inspect(Path(sys.argv[1]))
