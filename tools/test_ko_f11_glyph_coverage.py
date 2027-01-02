#!/usr/bin/env python3
"""Check the exact visible Korean F11 source labels against the guarded font glyph set.
No game data, account names or external font required. Hidden ImGui widget IDs
and control characters are not rendered with the Korean label face.
"""
import ast,re,sys
from pathlib import Path
s=(Path(sys.argv[1])/'src/overlay/input_bindings_ui.cpp').read_text(encoding='utf-8-sig')
a=s.index('labels[]');b=s.index('};',a);block=s[a:b]
match=re.search(r'glyphs\[\]\s*=\s*\{("(?:\\.|[^"\\])*")\}',s);assert match and 'ui_face_for(glyphs,1)' in s
raw_guard=ast.literal_eval(match.group(1));guard=set(raw_guard);assert len(raw_guard)==len(guard),'duplicate in existing deduplicated glyph guard'
visible=set();rows=0
for line in block.splitlines():
 values=re.findall(r'"(?:\\.|[^"\\])*"|nullptr',line)
 if not values:continue
 assert len(values)==4,('unexpected label format',line)
 rows+=1
 localized=ast.literal_eval(values[1]);widget='' if values[3]=='nullptr' else ast.literal_eval(values[3]).split('###',1)[0]
 visible.update((localized+widget).replace('\n','').replace('\r','').replace('\t',''))
assert rows>0
missing=sorted(visible-guard);extra=sorted(guard-visible)
print(f'F11 actual visible Korean labels={rows}; unique guarded glyphs={len(guard)}; missing={missing}; extra={extra}')
assert not missing and not extra,'F11 exact visible glyph guard mismatch'
