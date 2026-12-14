"""Invoke the native block writer after validating all source identities."""
import subprocess,struct
from verify import inputs, HERE
hd,src,rows,regions,guide,mask=inputs()
target=HERE/"Q024_66743AA8_TEST_ONLY.dds"
p=subprocess.Popen([str(HERE/"q024_bc3"),str(target),str(HERE/"CLEAN_Q024.dds")],stdin=subprocess.PIPE)
with p.stdin as pipe:
    pipe.write(hd)
    pipe.write(src.tobytes())
    pipe.write(guide.tobytes())
    pipe.write(mask.tobytes())
    for row in rows:
        pipe.write(struct.pack("<8i",*(4*v for v in row["cell_rect"]),*row["localized_bbox"]))
if p.wait():
    raise RuntimeError("BC3 writer refused source")

