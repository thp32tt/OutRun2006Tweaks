#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <shellapi.h>
#include <filesystem>

#include "hook_mgr.hpp"
#include "resource.h"
#include "plugin.hpp"
#include "game_addrs.hpp"

// Identity gate for this particular localization/wheel layout only.
// No executable is distributed or altered. Do not touch game data or hooks
// when the installed image has a different identity. No crypto provider is
// opened under loader lock: use the pinned, MIT-licensed portable header.
#include "ko_picosha2.hpp"
#include <array>

static bool Ko2DMatchesKnownLayout() noexcept {
    if (reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) != 0x400000u) return false;
    wchar_t path[32768]{};
    const DWORD n=GetModuleFileNameW(nullptr,path,DWORD(std::size(path)));
    if(!n || n>=std::size(path))return false;
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    struct Closing { HANDLE file; ~Closing(){CloseHandle(file);} } closing{f};
    LARGE_INTEGER length{};
    if(!GetFileSizeEx(f,&length)||length.QuadPart<65536||length.QuadPart>64LL*1024*1024)return false;
    try {
        using Byte=unsigned char;
        constexpr std::array<Byte,32> expected={0x68,0xce,0xb3,0x86,0x82,0x90,0x66,0xf8,0x45,0x5b,0x9d,0x02,0x73,0x20,0xaf,0x96,0x25,0x84,0x32,0x1f,0x3e,0x2e,0x8a,0x79,0xc7,0x28,0x41,0x49,0x5a,0x61,0x34,0xc3};
        picosha2::hash256_one_by_one digest; std::array<Byte,8192> block{}; LONGLONG total=0;
        for(;;){DWORD got=0;if(!ReadFile(f,block.data(),DWORD(block.size()),&got,nullptr))return false;
            if(!got)break;total+=got;if(total>length.QuadPart)return false;digest.process(block.begin(),block.begin()+got);}
        if(total!=length.QuadPart)return false;
        digest.finish();std::array<Byte,32> answer{};digest.get_hash_bytes(answer.begin(),answer.end());
        return answer==expected;
    } catch(...) {return false;}
}

void InitExceptionHandler(); // hooks_exceptions.cpp

namespace Module
{
	constexpr std::string_view TargetFilename = "OR2006C2C.exe";

	constexpr std::string_view IniFileName = "OutRun2006Tweaks.ini";
	constexpr std::string_view UserIniFileName = "OutRun2006Tweaks.user.ini";
	constexpr std::string_view LodIniFileName = "OutRun2006Tweaks.lods.ini";
	constexpr std::string_view OverlayIniFileName = "OutRun2006Tweaks.overlay.ini";
	constexpr std::string_view BindingsIniFileName = "OutRun2006Tweaks.input.ini";
	constexpr std::string_view LogFileName = "OutRun2006Tweaks.log";

	void init()
	{
		if (!DllHandle)
			return;

		ExeHandle = GetModuleHandle(nullptr);

		// Fetch paths of the DLL & EXE
		DllPath = Util::GetModuleFilePath(DllHandle);
		ExePath = Util::GetModuleFilePath(ExeHandle);

		// Setup Log & INI paths, always located next to the DLL instead of the EXE
		auto dllParent = DllPath.parent_path();
		LogPath = dllParent / LogFileName;
		IniPath = dllParent / IniFileName;
		UserIniPath = dllParent / UserIniFileName;
		LodIniPath = dllParent / LodIniFileName;
		OverlayIniPath = dllParent / OverlayIniFileName;
		BindingsIniPath = dllParent / BindingsIniFileName;

		Game::init();
	}

	void to_log()
	{
		// Print some info about the users setup to log, can come in useful for debugging issues
		spdlog::info("EXE module (base address: {:p}):", fmt::ptr(ExeHandle));
		spdlog::info("  File path: {}", ExePath.string());
		spdlog::info("  Header timestamp: {}", Util::GetModuleTimestamp(ExeHandle));
		spdlog::info("DLL module (base address: {:p}):", fmt::ptr(DllHandle));
		spdlog::info("  File path: {}", DllPath.string());
	}
};

void Plugin_Init()
{
	// setup our log & INI paths
	Module::init();

	// spdlog setup
	{
		std::vector<spdlog::sink_ptr> sinks;
		sinks.push_back(std::make_shared<spdlog::sinks::msvc_sink_mt>(true)); // Print logs to debug output
		try
		{
			sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(Module::LogPath.string(), true));
		}
		catch (const std::exception&)
		{
			// spdlog failed to open log file for writing (happens in some WinStore apps)
			// let's just try to continue instead of crashing
		}

		auto combined_logger = std::make_shared<spdlog::logger>("", begin(sinks), end(sinks));
#ifdef _DEBUG
		combined_logger->set_level(spdlog::level::debug);
#else
		combined_logger->set_level(spdlog::level::debug);
#endif
		spdlog::set_default_logger(combined_logger);
		spdlog::flush_on(spdlog::level::debug);

	}

	spdlog::info("OutRun2006Tweaks v" MODULE_VERSION_STR " - github.com/emoose/OutRun2006Tweaks");
	Module::to_log();

	if (!Settings::read(Module::IniPath))
		spdlog::error("Settings::read - Launching game with default OR2006Tweaks INI settings!");

	// Anything past this point counts as an override, and is what gets written
	// back out to the user INI.
	Settings::mark_base_values();

	if (std::filesystem::exists(Module::UserIniPath))
		Settings::read(Module::UserIniPath);

	int argc;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv)
	{
		bool changed = Settings::read_cmd_line(argc, argv);
		LocalFree(argv);
		if (changed)
		{
			// Prevent command-line overrides from being written back to ini
			spdlog::warn("Command-line overrides are in use, disabling INI writes.");
			Settings::DisableSettingsWrite = true;
		} 
	}

	if (Settings::UseNewInput)
	{
		spdlog::info("Wheel input: multi-device SDL raw input enabled; legacy DirectInput helpers remain inactive fallback");
	}
	else if (Settings::WheelInputCompatibility)
	{
		spdlog::info("Wheel input: legacy DirectInput compatibility fallback enabled");
	}

	Settings::to_log();

	Game::StartupTime = std::chrono::system_clock::now();

	// Create save folder if it doesn't exist, otherwise game will have issues writing savegame...
	auto saveFolder = Module::ExePath.parent_path() / "SaveGame";
	if (!std::filesystem::exists(saveFolder))
	{
		spdlog::warn("Plugin_Init: SaveGame folder doesn't exist, trying to create it...");
		try
		{
			std::filesystem::create_directory(saveFolder);
			spdlog::info("Plugin_Init: SaveGame folder created");
		}
		catch (const std::exception&)
		{
			spdlog::error("Plugin_Init: Failed to create SaveGame folder (may require permissions?) - game might have issues writing savegame!");
		}
	}

	InitExceptionHandler();

	HookManager::ApplyHooks();

	// Hooks declare which settings they read as they apply, so the snapshot and
	// the no-consumer check both have to wait until they've all run.
	Settings::mark_startup_values();
}

#include "Proxy.hpp"

BOOL APIENTRY DllMain(HMODULE hModule, int ul_reason_for_call, LPVOID lpReserved)
{
	DisableThreadLibraryCalls(hModule);

	if (ul_reason_for_call == DLL_PROCESS_ATTACH)
	{
		Module::DllHandle = hModule;
		proxy::on_attach(Module::DllHandle);

		static std::once_flag flag;
		std::call_once(flag, []{if(Ko2DMatchesKnownLayout())Plugin_Init(); else OutputDebugStringA("OutRun KO 2D: unknown image; mod is inactive, system DirectInput forwarded.\n");});
	}
	else if (ul_reason_for_call == DLL_PROCESS_DETACH)
	{
		proxy::on_detach();
	}

	return TRUE;
}
