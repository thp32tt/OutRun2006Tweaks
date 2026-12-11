"""Execute production startup/error paths with controlled I/O and allocator failures."""
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

def part(s, start, end):
    i = s.index(start)
    return s[i:s.index(end, i + len(start))]

def fixture(name, code, compiler):
    harness = (ROOT / f"tools/tests/loading_{name}.cpp.in").read_text()
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp, "run.cpp")
        src.write_text(harness.replace("// PRODUCTION", code))
        exe = Path(tmp, "test")
        subprocess.run(shlex.split(compiler) + ["-std=c++20", str(src), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=tmp, check=True)
    print(name, "PASS")

def run(name, root=ROOT, compiler="c++"):
    read = lambda f: (root / "src" / f).read_text()
    if name == "flac":
        code = read("hooks_flac.cpp").split("// CWaveFile class", 1)[1].split("\n",1)[1]
        fixture(name, code, compiler)
    elif name == "proxy":
        p = read("Proxy.cpp")
        # The rest of the resolver's assignments concern unrelated DLL exports.
        attach = part(p, "namespace proxy", "    DXGIDumpJournal_orig =") + p[p.rindex("    return true;"):]
        fixture(name, part(p, "// dinput8.dll", "// dxgi.dll") + attach + read("dllmain.cpp").split('#include "Proxy.hpp"')[1], compiler)
    else:
        p = read("hooks_exceptions.cpp")
        # Actual primary-log write, ZIP assembly and cleanup; inject Win32 and
        # miniz outcomes independently, with real temp files for optional adds.
        body = part(p, "    // Logs exception into buffer", "    // Write a compact")
        body += part(p, "    // ZIP up the dump", "    // Exit the application")
        declarations = part(p, "    wchar_t     modulename", "    // Write minidump")
        vars = part(p, "    bool zip_created", "    // ZIP up")
        fixture(name, "bool filter() {\n" + declarations + vars + """
    int ExceptionInfo = 0;
    dumpWritten = true;
    wcscpy(dump_filename,L"dump"); wcscpy(crash_signature_filename,L"signature");
    wcscpy(re4t_log_filename,L"runtime");
    // Inject successful producers other than the real primary log below.
#ifdef TEST_PRODUCERS
    TEST_PRODUCERS;
#endif
""" + body + "return zip_created; }", compiler)
if __name__ == "__main__":
    import sys
    for case in (sys.argv[1:] or ["crash", "flac", "proxy"]):
        run(case)
