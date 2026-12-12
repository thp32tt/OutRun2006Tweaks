"""Attest AC preview call sites using Build's pinned canonical input.

Only metadata appears in logs. If given, the local C++ fixture reads
read-only proof windows by stdin. It never executes the game or writes a dump.
"""
import argparse
from pathlib import Path
import struct
import subprocess

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_IMM, X86_OP_MEM
from verify_original_player_callback_abi import extract_canonical_exe, fnv64


def check(condition, diagnostic):
    if not condition:
        raise ValueError(diagnostic)


def inspect(path, fixture):
    # Import the existing SHA256/PE gate. It validates before parsing a slice.
    windows = [(0x46a560, 0x46ba20), (0x46c0fa, 0x46c1bf),
               (0x49f4d0, 0x49f510), (0x4052b0, 0x4052bb)]
    spans = [extract_canonical_exe(path, a, b-a) for a, b in windows]
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True

    def decode(a, b):
        src = extract_canonical_exe(path, a, b-a)
        return list(md.disasm(src, a)), fnv64(src)

    def target(instr, kind):
        return (instr.operands[0].imm if instr.mnemonic == kind and
                instr.operands[0].type == X86_OP_IMM else None)

    for callback, parent, edge, leaf, stop, ret, abi, groups, shadow in (
            (0x49f4d0, 0x46c090, 0x46c102, 0x46a560, 0x46ae70, 0x46ae6d,
             0x0635253dadcf184c, [(0x46a640, 0x46a6c3), (0x46a71d, 0x46ab76),
                                  (0x46acb7, 0x46ae5d)], 0x46ac76),
            (0x49f500, 0x46c140, 0x46c1b2, 0x46ae70, 0x46ba20, 0x46ba14,
             0x45562f052e464afb, [(0x46b02c, 0x46b657), (0x46b7a3, 0x46b9f8)], 0x46b766)):
        cb, _ = decode(callback, callback+16)
        check(target(cb[0], 'jmp') == parent, 'event callback target changed')
        caller, _ = decode(parent, edge+13)
        ins, digest = decode(edge-8, edge+13)
        check(digest == abi and any(i.address == edge for i in caller), 'caller drift')
        check([i.mnemonic for i in ins] ==
              ['movsx', 'push', 'push', 'push', 'call', 'add', 'call'], 'cdecl sequence')
        check(ins[0].op_str == 'ecx, byte ptr [edi + 0x11]' and
              [i.op_str for i in ins[1:4]] == ['0', 'ecx', 'edi'] and
              ins[4].address == edge and target(ins[4], 'call') == leaf and
              ins[5].op_str == 'esp, 0x20', 'unexpected model ABI')
        model, _ = decode(leaf, stop)
        check([(i.address, i.op_str) for i in model if i.mnemonic == 'ret'] == [(ret, '')],
              'callee cleanup changed')
        pairs = [(i.address, target(i, 'call')) for i in model
                 if target(i, 'call') in (0x4052b0, 0x4052c0)]
        expected = [(p, t) for a, b in groups for p, t in ((a, 0x4052b0), (b, 0x4052c0))]
        check(pairs == expected, 'unverified selector queue boundaries')
        check(any(i.address == shadow and target(i, 'call') == 0x49a650 for i in model),
              'selector shadow no longer a standalone nullsub')
        if leaf == 0x46ae70:
            check(any(i.address == 0x46afb9 and any(o.type == X86_OP_MEM and
                      o.mem.disp == 0x64d198 and o.size == 4 for o in i.operands) for i in model)
                  and struct.unpack('<i', extract_canonical_exe(path, 0x64d198, 4))[0] == -1,
                  'alternate override drift')
        print(f"AC_PREVIEW_ABI_PASS callback={callback:X} call={edge:X} leaf={leaf:X} "
              f"groups={len(groups)}")

    tags = extract_canonical_exe(path, 0x5b0cb8, 30 * 0x128)
    rows = extract_canonical_exe(path, 0x5b2f68, 30 * 4)
    for n in range(30):
        off = n * 0x128
        check(struct.unpack_from('<I', rows, n * 4)[0] == 0x5b0cb8 + off, 'layout pointer drift')
        body, hood = struct.unpack_from('<II', tags, off)
        expected = 4 if n in (1, 9, 16, 24) else 16
        check(hood == (body & 0xffff0000) | expected, 'alternate part drift')
        aux = struct.unpack_from('<I', tags, off+0x14)[0]
        check(aux == {0: 0x1001a, 8: 0x9001b, 15: 0x14e001a}.get(n, 0xffffffff), 'aux part drift')
    print('AC_PREVIEW_MODEL_METADATA_PASS rows=30')
    if fixture:
        subprocess.run([str(fixture.resolve()), '--stdin'], input=b''.join(spans), check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('image', type=Path)
    parser.add_argument('--fixture', type=Path)
    args = parser.parse_args()
    inspect(args.image, args.fixture)
