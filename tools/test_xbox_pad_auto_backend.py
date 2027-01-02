#!/usr/bin/env python3
"""Compile production FFB detection and saved backend selection with Windows API fixture."""
import pathlib,subprocess,tempfile,sys
root=pathlib.Path(sys.argv[1]);cpp=(root/'src/input_manager.cpp').read_text();hpp=(root/'src/input_manager.hpp').read_text()
def part(s,a,b):
 i=s.index(a);return s[i:s.index(b,i)]
pre=r'''
#include <cassert>
#include <algorithm>
#include <array>
#include <optional>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <iostream>
#include <cstring>
#include "pad_input_policy.hpp"
#define stricmp strcasecmp
using UINT=unsigned int;using DWORD=unsigned int;using WORD=unsigned short;using LPVOID=void*;using BOOL=int;
#define CALLBACK
#define DIENUM_CONTINUE 1
#define DIENUM_STOP 0
#define DI8DEVTYPE_GAMEPAD 0x15
#define DI8DEVTYPE_DRIVING 0x16
#define GET_DIDEVICE_TYPE(v) ((v)&255)
#define LOWORD(w) (WORD(w))
#define HIWORD(w) (WORD((w)>>16))
#define MAKELONG(a,b) (DWORD(WORD(a))|(DWORD(WORD(b))<<16))
#define RIM_TYPEHID 2
#define RIDI_DEVICEINFO 0x2000000b
#define RIDI_DEVICENAME 0x20000007
struct DIDEVICEINSTANCEA {struct {DWORD Data1;} guidProduct;DWORD dwDevType;};using LPCDIDEVICEINSTANCEA=const DIDEVICEINSTANCEA*;
struct RAWINPUTDEVICELIST{int hDevice; DWORD dwType;};
struct RID_DEVICE_INFO{DWORD cbSize,dwType;struct {DWORD dwVendorId,dwProductId;}hid;};
struct Device{std::string path;DWORD vid,pid;};
std::vector<Device> devices;bool failList=false;
UINT GetRawInputDeviceList(RAWINPUTDEVICELIST* dst,UINT* count,UINT){
 if(failList)return UINT(-1);*count=UINT(devices.size());if(!dst)return 0;for(UINT i=0;i<*count;++i)dst[i]={int(i),RIM_TYPEHID};return *count;
}
UINT GetRawInputDeviceInfoA(int handle,UINT type,void* data,UINT* bytes){
 const auto& d=devices.at(handle);if(type==RIDI_DEVICEINFO){auto* i=(RID_DEVICE_INFO*)data;i->dwType=RIM_TYPEHID;i->hid.dwVendorId=d.vid;i->hid.dwProductId=d.pid;return sizeof(RID_DEVICE_INFO);}
 if(type==RIDI_DEVICENAME){*bytes=UINT(d.path.size()+1);if(!data)return 0;std::memcpy(data,d.path.c_str(),*bytes);return *bytes;}return UINT(-1);
}
'''
# Test original callback under identical platform facts. New source detector is
# extracted unchanged together with its HID evidence function.
new='struct FfbProbe' in cpp
if new: fn=part(cpp,'bool is_confirmed_xinput_gamepad','bool has_attached_ffb_wheel')
else: fn=part(cpp,'BOOL CALLBACK detect_ffb_device','bool has_attached_ffb_wheel')
probe=r'''
bool requiresLegacy(DIDEVICEINSTANCEA d,bool preserve){
 #if NEW_PROBE
 FfbProbe p{preserve,false};detect_ffb_device(&d,&p);return p.found;
 #else
 bool dinput=false;detect_ffb_device(&d,&dinput);return dinput;
 #endif
}
int main(){
 int n=0;
 auto check=[&](bool ok,const char* label){std::cout<<(ok?"PASS ":"FAIL ")<<label<<"\n";n+=!ok;};
 DIDEVICEINSTANCEA gamepad{{MAKELONG(0x045e,0x028e)},DI8DEVTYPE_GAMEPAD},wheel{{MAKELONG(0x045e,0x028e)},DI8DEVTYPE_DRIVING};
 devices={{"HID#VID_045E&PID_028E",0x045e,0x028e}};
 check(requiresLegacy(gamepad,false),"unknown FFB gamepad keeps legacy DInput");
 devices[0].path+="&IG_00";
 check(!requiresLegacy(gamepad,false),"proven XInput can use normal automatic path");
 check(requiresLegacy(gamepad,true),"legacy raw profile blocks new global backend switch");
 check(requiresLegacy(wheel,false),"wheel still keeps DInput even with IG_");
 devices[0].pid=0x9999;
 check(requiresLegacy(gamepad,false),"different VID/PID does not prove identity");
 devices[0].pid=0x028e;failList=true;
 check(requiresLegacy(gamepad,false),"enumeration failure fails conservative");
 std::cout<<"FAILURES="<<n<<"\n";return !!n;
}
'''
with tempfile.TemporaryDirectory() as d:
 exe=pathlib.Path(d)/'fixture';subprocess.run(['g++','-std=c++17','-I',str(root/'src'),'-x','c++','-','-o',str(exe)],input='#define NEW_PROBE '+str(int(new))+'\n'+pre+fn+probe,text=True,check=True)
 sys.exit(subprocess.run([str(exe)]).returncode)
