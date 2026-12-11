#!/usr/bin/env python3
"""Compile extracted production C++ for startup, cache and FLAC guards."""
import argparse
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, default=ROOT)
parser.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
parser.add_argument("--case", choices=["directory", "lru", "flac", "image", "crash", "proxy", "flac-oom"])
args = parser.parse_args()

def source(path):
    return (args.root / path).read_text(encoding="utf-8")

def between(text, start, end):
    pos = text.index(start)
    return text[pos:text.index(end, pos + len(start))]

texture = source("src/hooks_textures.cpp")
flac = source("src/hooks_flac.cpp")
dll = source("src/dllmain.cpp")
check = r'''
#include <algorithm>
#include <cassert>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <list>
#include <new>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unordered_set>
using namespace std::string_view_literals;
'''

def directory():
    return check + between(texture, "class DirectoryFileCache", "// Keep compile-time negative") + r'''
int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    assert(argc == 2);
    fs::path root = argv[1];
    auto missing = root / "absent";
    auto file = root / "not-a-directory";
    auto dir = root / "assets" / "stage";
    fs::create_directories(dir);
    std::ofstream(file) << "ordinary misconfigured optional root";
    auto asset = dir / "optional.dds";
    std::ofstream(asset) << 'x';
    DirectoryFileCache empty(missing);
    assert(!empty.exists(missing));
    DirectoryFileCache ok(dir.parent_path());
    assert(ok.exists(dir) && ok.exists(asset));
    try {
        DirectoryFileCache broken(file);
        assert(!broken.exists(file));
    } catch (...) { return 11; }
    return 0;
}
'''

def lru():
    promotions = re.findall(
        r"lru_list\.(?:erase|splice)\([^\n]+\);\s*"
        r"(?:lru_list\.push_front\(filename\);\s*)?"
        r"(?:found->second\.lru_iterator = lru_list\.begin\(\);\s*)?",
        texture,
    )
    promotions = [p for p in promotions if "lru_iterator" in p]
    assert len(promotions) == 2, promotions
    result = check + r'''
static bool fail = false;
template<class T> struct FailAllocator {
    using value_type = T;
    FailAllocator() = default;
    template<class U> FailAllocator(const FailAllocator<U>&) {}
    T* allocate(size_t n) {
        if (fail) throw std::bad_alloc();
        return std::allocator<T>{}.allocate(n);
    }
    void deallocate(T* p, size_t n) { std::allocator<T>{}.deallocate(p, n); }
    bool operator==(const FailAllocator&) const noexcept { return true; }
};
using List = std::list<std::filesystem::path, FailAllocator<std::filesystem::path>>;
'''
    for i, snippet in enumerate(promotions):
        result += f"int test{i}() {{\n" + r'''
    List lru_list{"first", "second"};
    const auto filename = lru_list.back();
    struct { struct { List::iterator lru_iterator; } second; } entry;
    auto* found = &entry;
    found->second.lru_iterator = std::prev(lru_list.end());
    fail = true;
    try {
''' + snippet + r'''
    } catch (...) { return 21; }
    fail = false;
    assert(lru_list.size() == 2);
    assert(lru_list.front() == filename);
    assert(found->second.lru_iterator == lru_list.begin());
    return 0;
}
'''
    return result + "int main() { if (int result = test0()) return result; return test1(); }\n"

def flac_case():
    helpers = ""
    if "static bool ParseFlacLoopSample" in flac:
        helpers = between(flac, "static bool ParseFlacLoopSample", "void CFLACFile::MetadataCallback(")
    pos = flac.index("void CFLACFile::MetadataCallback(")
    branch = between(flac[pos:], "else if (metadata->type == FLAC__METADATA_TYPE_VORBIS_COMMENT)",
                     "void CFLACFile::ErrorCallback(")
    return check + '#include <strings.h>\n#define _strnicmp strncasecmp\n' + helpers + r'''
using FLAC__uint64 = std::uint64_t;
constexpr unsigned FLAC__METADATA_TYPE_VORBIS_COMMENT = 4;
struct Comment { const char* entry; unsigned length; };
struct Metadata {
    unsigned type = FLAC__METADATA_TYPE_VORBIS_COMMENT;
    struct { struct { unsigned num_comments; Comment* comments; } vorbis_comment; } data;
};
namespace spdlog { template<class... T> void debug(T...) {} template<class... T> void info(T...) {} }
struct Format { unsigned nBlockAlign = 4; };
struct FakeFlac {
    Format format;
    Format* m_pwfx_4 = &format;
    FLAC__uint64 m_totalSamples = 1'000;
    FLAC__uint64 m_loopStart = 0, m_loopEnd = 0;
    bool m_loopEnabled = false;
};
void testCallback(FakeFlac* pThis, Metadata* metadata) {
    if (false) {}
''' + branch + r'''
bool test(std::initializer_list<std::string_view> texts, bool expected, unsigned end = 0) {
    Comment entries[3]{};
    unsigned i = 0;
    for (const auto text : texts) entries[i++] = {text.data(), static_cast<unsigned>(text.size())};
    Metadata m; m.data.vorbis_comment = {i, entries};
    FakeFlac player;
    try { testCallback(&player, &m); } catch (...) { return false; }
    return player.m_loopEnabled == expected && (!expected || (player.m_loopStart == 10 && player.m_loopEnd == end));
}
int main() {
    if (!test({"LOOPSTART=10", "LOOPEND=30"}, true, 30) ||
        !test({"loopstart=10", "LOOPLENGTH=21"}, true, 30)) return 31;
    if (!test({"LOOPSTART=unknown", "LOOPEND=30"}, false) ||
        !test({"LOOPSTART=18446744073709551616", "LOOPEND=30"}, false) ||
        !test({"LOOPSTART=10", "LOOPEND=1001"}, false) ||
        !test({"LOOPSTART=10", "LOOPEND=20ms"}, false) ||
        !test({"LOOPSTART=10", "LOOPLENGTH=0"}, false) ||
        !test({"LOOPSTART=10", "LOOPLENGTH=18446744073709551615"}, false)) return 32;
    return 0;
}
'''

def image():
    assert "static bool HasReadableExecutableRange" in dll, "startup range check is missing"
    policy = source("src/exe_startup_guard.hpp")
    init = between(dll, "void Plugin_Init()", "#include \"Proxy.hpp\"")
    assert init.index("if (!Module::HasSupportedBaseLayout())") < init.index("Game::init();")
    assert init.index("if (Settings::VREnabled && !Module::HasSupportedVrLayout())") < init.index("Game::init();")
    assert init.index("Game::init();") < init.index("HookManager::ApplyHooks();")
    production = between(dll, "static bool HasReadableExecutableRange", "void init()")
    return check + policy.replace("#pragma once", "") + r"""
#include <vector>
using HMODULE = void*;
struct D3DPRESENT_PARAMETERS { std::uint32_t mock[14]; };
struct MEMORY_BASIC_INFORMATION {
    void* BaseAddress;
    void* AllocationBase;
    size_t RegionSize;
    unsigned State;
    unsigned Type;
    unsigned Protect;
};
constexpr unsigned MEM_COMMIT = 0x1000, MEM_IMAGE = 0x1000000;
constexpr unsigned PAGE_NOACCESS = 1, PAGE_READONLY = 2, PAGE_READWRITE = 4, PAGE_WRITECOPY = 8;
constexpr unsigned PAGE_EXECUTE_READ = 0x20, PAGE_EXECUTE_READWRITE = 0x40;
constexpr unsigned PAGE_EXECUTE_WRITECOPY = 0x80, PAGE_GUARD = 0x100;
static std::vector<std::uint8_t> exe(0x600000);
static HMODULE ExeHandle = exe.data();
static unsigned codeProtect = PAGE_EXECUTE_READ;
static size_t dataEnd = exe.size();
static bool ownershipMismatch = false;
std::uint8_t* exe_ptr(std::uintptr_t rva) { return exe.data() + rva; }
std::size_t VirtualQuery(const void* address, MEMORY_BASIC_INFORMATION* out, std::size_t size) {
    const auto number = reinterpret_cast<std::uintptr_t>(address);
    const auto base = reinterpret_cast<std::uintptr_t>(exe.data());
    if (number < base || number - base >= dataEnd) return 0;
    constexpr size_t split = 0x100000;
    const bool code = number - base < split;
    *out = {exe.data() + (code ? 0 : split), ownershipMismatch ? nullptr : ExeHandle,
        code ? split : dataEnd - split, MEM_COMMIT, MEM_IMAGE,
        code ? codeProtect : PAGE_READWRITE};
    return size;
}
""" + production + r"""
using OutRunStartup::ContainsImageRange;
int main() {
    constexpr std::uintptr_t image = 0x400000;
    assert(ContainsImageRange(image, 0x400000, 0x1000, 0x400ff9, 7));
    assert(!ContainsImageRange(image, 0x400000, 0x1000, 0x400ffa, 7));
    assert(!ContainsImageRange(image, 0x401000, 0x1000, 0x400fff, 1));
    assert(!ContainsImageRange(image, 0x401000, 0x1000, 0x401000, 0));
    assert(!ContainsImageRange(image, 0x400000, 0x1000,
        std::numeric_limits<std::uintptr_t>::max(), 7));
    assert(HasSupportedBaseLayout()); // Compatible 2D with no VR signatures.
    assert(!HasSupportedVrLayout());
    const std::uint8_t material[] = {0x52, 0xe8, 0x79, 0x43, 0x00, 0x00};
    const std::uint8_t ui[] = {0x8b, 0x44, 0x24, 0x0c, 0x83, 0xec, 0x10,
        0x50, 0x8d, 0x4c, 0x24, 0x08, 0x51, 0xe8, 0x7e, 0x0e};
    const std::uint8_t result[] = {0xe8, 0xdd, 0x57, 0xf9, 0xff};
    std::memcpy(exe_ptr(0x4901), material, sizeof(material));
    std::memcpy(exe_ptr(0x49940), ui, sizeof(ui));
    std::memcpy(exe_ptr(0x975ee), result, sizeof(result));
    assert(HasSupportedVrLayout());
    exe[0x49940] = 0;
    assert(!HasSupportedVrLayout() && HasSupportedBaseLayout());
    ownershipMismatch = true;
    assert(!HasSupportedBaseLayout());
    ownershipMismatch = false;
    codeProtect = PAGE_EXECUTE_READ | PAGE_GUARD;
    assert(!HasSupportedBaseLayout());
    codeProtect = PAGE_READWRITE;
    assert(!HasSupportedBaseLayout());
    codeProtect = PAGE_EXECUTE_READ;
    dataEnd = 0x55b25e; // Last fixed global would cross the mapped range.
    assert(!HasSupportedBaseLayout());
    return 0;
}
"""

tests = {"directory": directory, "lru": lru, "flac": flac_case, "image": image}
failed = False
for name, generate in tests.items():
    if args.case and name != args.case:
        continue
    try:
        with tempfile.TemporaryDirectory(prefix="outrun-load-") as tmp:
            fixture = Path(tmp) / "test.cpp"
            fixture.write_text(generate(), encoding="utf-8")
            binary = Path(tmp) / "run"
            subprocess.run(shlex.split(args.compiler) + ["-std=c++20", str(fixture), "-o", str(binary)], check=True)
            subprocess.run([str(binary), tmp], check=True)
            print(f"{name}: PASS")
    except (AssertionError, subprocess.CalledProcessError) as e:
        print(f"{name}: FAIL ({e})")
        failed = True
from verify_loading_evidence_failures import run as run_failure_case
for name, case in (("crash", "crash"), ("proxy", "proxy"), ("flac-oom", "flac")):
    if not args.case or args.case == name:
        try:
            run_failure_case(case, args.root, args.compiler)
        except (AssertionError, subprocess.CalledProcessError) as e:
            print(f"{name}: FAIL ({e})")
            failed = True
raise SystemExit(int(failed))
