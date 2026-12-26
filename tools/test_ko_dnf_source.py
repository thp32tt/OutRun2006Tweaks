#!/usr/bin/env python3
"""Check the verified DNF producer is isolated from generic result/ESC/world paths."""
from pathlib import Path
r=Path(__file__).resolve().parents[1]
h=(r/'src/hooks_uiscaling.cpp').read_text(encoding='utf-8')
k=(r/'src/ko_desktop_runtime.cpp').read_text(encoding='utf-8')
p=(r/'src/ko_dnf_call.hpp').read_text(encoding='utf-8')
assert 'static_assert(OutRunStagePrintfCalls[1] == 0x97727);' in h
assert 'i == 1 ? DnfPrintfEnter : OutRunStagePrintfEnter' in h
assert 'i == 1 ? DnfPrintfLeave : OutRunStagePrintfLeave' in h
assert 'Dnf::pending.enter' in h and 'Dnf::pending.leave' in h
assert h.index('Dnf::pending.enter')>h.index('static void DnfPrintfEnter')
assert 'Dnf::pending.take(reinterpret_cast<uintptr_t>(slot))' in k
assert 'if(resultOnly && !Dnf::accepts(dnfOwned,row->id))return;' in k
assert 'if(resultOnly && !dnfOwned)return;' in k
assert 'state==0x13 || state==0x14 || state==0x15' in p
assert 'Route::ResultHud' in k and 'Route::ResultDesktop' in k
assert 'matches(0x97703,dnfLayoutBytes)' in k and 'callTarget(0x9770e,0x2c370)' in k
assert 'x=dx+(c.x+c.dnfWidth)*mx-dimensions.x' in k
assert 'if(!stereoRoute(route) || hudGate.maySuppress())' in k
assert 'stereoRoute(route)' in k[k.index('void draw()'):]
assert 'callTarget(0x97727,sumo)' in k and 'Module::exe_ptr(0x9772c)' in k
assert 'table[1080]==original' in k and 'if(!row)row=lookup(table,original);' in k
assert 'list=ImGui::GetWindowDrawList();' in k and 'if(ownResultList){list->PopClipRect();ImGui::End();}' in k
print('DNF exact native input slot and separately armed finite HUD route: PASS')
