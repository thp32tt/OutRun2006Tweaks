#!/usr/bin/env python3
import configparser
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
launcher = (root / "Start-OutRun.cmd").read_text(encoding="utf-8")
ini = (root / "OutRun2006Tweaks.ini").read_text(encoding="utf-8")
ui = (root / "src/overlay/settings_ui.cpp").read_text(encoding="utf-8")
plugin = (root / "src/plugin.hpp").read_text(encoding="utf-8")
vr = (root / "src/vr/settings.cpp").read_text(encoding="utf-8")

for forced in (
    "-VR.QuestCockpitV2SeatBack=",
    "-VR.QuestCockpitV2SeatDown=",
    "-VR.QuestCockpitV2SeatRight=",
    "-VR.QuestCockpitV2PassengerVisible=",
):
    assert forced not in launcher, forced

for default in ("QuestCockpitV2SeatBack = -0.08", "QuestCockpitV2SeatDown = 0.08", "QuestCockpitV2SeatRight = 0.0"):
    assert default in ini, default

assert "VRQuestCockpitV2ReleaseSeatBackDefault = -0.08f" in plugin
assert "VRQuestCockpitV2ReleaseSeatDownDefault = 0.08f" in plugin
assert "VRQuestCockpitV2ReleaseSeatRightDefault = 0.0f" in plugin
assert "VRQuestCockpitV2ReleaseSeatBackDefault," in vr
assert "VRQuestCockpitV2ReleaseSeatDownDefault," in vr
assert "VRQuestCockpitV2ReleaseSeatRightDefault," in vr
assert 'ImGui::Button("Save Cockpit View")' in ui
assert 'ImGui::Button("Reset Cockpit View")' in ui
assert "Settings::write(Module::UserIniPath)" in ui
assert "VRQuestCockpitV2SeatBack = Settings::VRQuestCockpitV2ReleaseSeatBackDefault" in ui
assert "VRQuestCockpitV2SeatDown = Settings::VRQuestCockpitV2ReleaseSeatDownDefault" in ui
assert "VRQuestCockpitV2SeatRight = Settings::VRQuestCockpitV2ReleaseSeatRightDefault" in ui

# The Linux core smoke job also exercises the *actual* settings.cpp, INI
# parser/writer and seat trim with the profile passed by Start-OutRun.cmd.
# Only the Win32/console APIs are replaced. Never read or write a real profile.
if sys.platform.startswith("linux"):
    bootstrap = (root / "src/dllmain.cpp").read_text(encoding="utf-8")
    log_policy = bootstrap[bootstrap.index("static bool ParseIniBool("):
                           bootstrap.index("// Release packages are deliberately")]
    assert 'set "OUTRUN_VR_FILE_LOG=0"' in launcher
    args = re.findall(r"(?m)^\s*(-[\w.]+=[^\s^]+)", launcher)
    assert "-VR.AntiAliasing=2" in args and "-VR.FileLogging=false" in args

    with tempfile.TemporaryDirectory(prefix="cockpit-save-") as folder:
        work = Path(folder)
        (work / "spdlog").mkdir()
        (work / "spdlog/spdlog.h").write_text(r"""
namespace spdlog {
template<class... T> void info(const T&...) {}
template<class... T> void warn(const T&...) {}
template<class... T> void error(const T&...) {}
}
""")
        (work / "Windows.h").write_text(r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include <strings.h>
using errno_t=int;
using DWORD=unsigned long;
#define _stricmp strcasecmp
#define stricmp strcasecmp
#define _wcsicmp wcscasecmp
constexpr int CP_UTF8=65001;
inline int _wfopen_s(FILE** out, const wchar_t* path, const wchar_t*) {
    *out=std::fopen(std::filesystem::path(path).c_str(),"r");
    return *out ? 0 : 1;
}
inline int WideCharToMultiByte(int, int, const wchar_t* s, int n,
                              char* out, int size, void*, void*) {
    if (out) {
        assert(n<=size);
        for(int i=0;i<n;++i) { assert(s[i]<128); out[i]=char(s[i]); }
    }
    return n;
}
""")
        source = work / "save.cpp"
        source.write_text(r"""
#include "src/settings.cpp"
#include "src/vr/game/v003_cockpit_hotkeys.hpp"
void CDSwitcher_ReadIni(const std::filesystem::path&) {}
namespace Module {
const std::filesystem::path IniPath="OutRun2006Tweaks.ini", UserIniPath="OutRun2006Tweaks.user.ini";
const wchar_t* logEnv=L"";
DWORD GetEnvironmentVariableW(const wchar_t* key, wchar_t* value, DWORD size) {
    assert(!wcscmp(key,L"OUTRUN_VR_FILE_LOG") && wcslen(logEnv)<size);
    wcscpy(value,logEnv);
    return wcslen(value);
}
void GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key,
                              const wchar_t* fallback, wchar_t* out, DWORD size, const char* file) {
    assert(!wcscmp(section,L"VR") && !wcscmp(key,L"FileLogging"));
    std::wstring text=fallback;
    inih::INIReader ini{std::filesystem::path(file)};
    for(const auto& s:ini.Sections())
        if(!strcasecmp(s.c_str(),"VR"))
            for(const auto& [k,v]:ini.Get(s))
                if(!strcasecmp(k.c_str(),"FileLogging")) text.assign(v.begin(),v.end());
    assert(text.size()<size);
    wcscpy(out,text.c_str());
}
""" + log_policy + r"""
}
int main(int argc, char** argv) {
    using namespace Settings;
    Setting<int> aa{"VR","AntiAliasing",2}, width{"VR","RenderWidth",0}, height{"VR","RenderHeight",0};
    Setting<bool> vr{"VR","TransparencySupersampling",false}, gfx{"Graphics","TransparencySupersampling",true};
    Setting<bool> telemetry{"VR","Telemetry",false}, keys{"VR","QuestCockpitV2Hotkeys",true};
    Setting<float> hud{"VR","HudScale",0.55f}, seat{"VR","QuestCockpitV2SeatBack",-0.08f};
    const auto& file=Module::UserIniPath;
    assert(read(Module::IniPath));
    mark_base_values();
    if(std::filesystem::exists(file)) assert(read(file));
    const auto userLog=Module::FileLoggingEnabled();
    std::vector<std::wstring> args;
    for(int i=0;i<argc;++i) args.emplace_back(argv[i],argv[i]+std::strlen(argv[i]));
    std::vector<wchar_t*> pointers;
    for(auto& s:args) pointers.push_back(s.data());
    const bool launch=read_cmd_line(argc,pointers.data());
    assert(launch==(argc>1));
    auto check=[&] {
        if(launch) {
            assert(aa.get()==2 && width.get()==2496 && height.get()==2688);
            assert(!vr && !gfx && !telemetry && hud.get()==0.55f);
        }
        Module::logEnv=L"0"; assert(!Module::FileLoggingEnabled());
        Module::logEnv=L"1"; assert(Module::FileLoggingEnabled());
        Module::logEnv=L"";
    };
    check();
    // Ctrl+I and F11 Save Cockpit View; reset the seat and save again.
    seat=OutRunVR::CockpitKeys::Trim(seat.get(),-1,-1.2f,1.2f);
    keys=true;
    assert(write(file));
    check();
    std::filesystem::copy_file(file,"first.ini");
    seat=-0.08f;
    assert(write(file));
    check();
    if(launch) {
        assert(write("other.ini"));
        assert(write("missing.ini"));
    }
    // Report both the raw INI comparison and boot policy on the next launch.
    return (userLog!=Module::FileLoggingEnabled()) + 2*write("broken.ini");
}
""")
        exe = work / "save"
        subprocess.run(["g++", "-std=c++20", "-fsanitize=undefined", "-fno-sanitize-recover=all",
                        "-I", str(work), "-I", str(root), "-I", str(root / "external/ini-cpp/ini"),
                        str(source), "-o", str(exe)], check=True)

        def values(text):
            config = configparser.ConfigParser(interpolation=None)
            config.optionxform = str
            config.read_string(text)
            return {(s, k): v for s in config.sections() for k, v in config.items(s)}

        prefs = ("[Graphics]\nTransparencySupersampling=true\n[VR]\nAntiAliasing=4\n"
                 "RenderWidth=2160\nRenderHeight=2304\nTransparencySupersampling=true\nHudScale=0.65\n")
        other = "[VR]\nAntiAliasing=0\nFileLogging=0\nRenderWidth=900\n"
        broken = "[VR]\nRenderWidth=800\nRenderWidth=900\n"
        cases = [
            ("plain", prefs, []), ("profile", prefs, args), ("empty", "", args),
            ("missing", None, args), ("only-seat", "[VR]\nQuestCockpitV2SeatBack=0.10\n", args),
            ("repeat", prefs, ["-vr.antialiasing=1", "-VR.HudScale=0.70"] + args),
            ("bad-flag", prefs + "QuestCockpitV2Hotkeys=false\n", args + ["-VR.QuestCockpitV2Hotkeys=bogus"]),
            ("log-on", prefs + "FileLogging=true\nTelemetry=true\n", args),
            ("log-off", "[VR]\nFileLogging=false\n", args),
            ("log-off-plain", "[VR]\nFileLogging=false\n", []),
            ("log-plain", "[VR]\nFileLogging=1\n", []),
            ("case", "[vR]\nfIleLogging=YES\nrenderWIDTH=1920\n", args),
            ("empty-key", "[VR]\nFileLogging=\nRenderWidth=\nHudScale=invalid\n", args),
        ]
        errors = []
        for name, start, cli in cases:
            profile = work / name
            profile.mkdir()
            (profile / "OutRun2006Tweaks.ini").write_text(ini)
            user = profile / "OutRun2006Tweaks.user.ini"
            if start is not None:
                user.write_text(start)
            (profile / "other.ini").write_text(other)
            (profile / "broken.ini").write_text(broken)
            r = subprocess.run([str(exe), *cli], cwd=profile)
            assert r.returncode in range(4), (name, r.returncode)
            if r.returncode & 1:
                errors.append((name, "logging changed on restart"))
            if r.returncode & 2 or (profile / "broken.ini").read_text() != broken:
                errors.append((name, "malformed profile not protected"))
            want = values(start or "")
            seat = float(want.pop(("VR", "QuestCockpitV2SeatBack"), "-0.08"))
            want.pop(("VR", "QuestCockpitV2Hotkeys"), None)
            for path in (profile / "first.ini", user):
                saved = values(path.read_text())
                if path != user:
                    assert abs(float(saved.pop(("VR", "QuestCockpitV2SeatBack"))) - (seat - 0.02)) < 1e-6
                if saved != want:
                    errors.append((name, path.name, saved, want))
            if cli:
                if values((profile / "other.ini").read_text()) != values(other):
                    errors.append((name, "wrong profile"))
                assert not values((profile / "missing.ini").read_text())
        assert not errors, errors
        print(f"PASS: {len(cases)} INI profiles, seat save/reset, CLI isolation and next-boot log policy")
print("PASS: v0.03 cockpit seat/passenger persistence and F11 save/reset controls are wired")
