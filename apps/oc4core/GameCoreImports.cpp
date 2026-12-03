#include "GameCoreImports.h"

#ifndef _WIN32

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>
#ifdef __APPLE__
#include <crt_externs.h>
#include <mach-o/dyld.h>
#endif

// The game core is linked directly here: the host calls it by its symbols, and it answers the few
// Windows questions it asks through the compatibility layer in gamecore/compat/posix.
void DLLPublishToPython();

namespace oc4::host
{
	namespace
	{
		std::filesystem::path runningGameCore()
		{
			Dl_info info{};
			if (!dladdr(reinterpret_cast<const void*>(&DLLPublishToPython), &info) || !info.dli_fname)
				throw std::runtime_error("cannot locate the game core");
			return info.dli_fname;
		}

		bool sameFile(const std::filesystem::path& a, const std::filesystem::path& b)
		{
			std::error_code ec;
			return std::filesystem::equivalent(a, b, ec);
		}

		// Where the system looks for libraries first, before their own paths: a mod's own game core
		// is found there by its name (the program's is the same name, elsewhere).
#ifdef __APPLE__
		constexpr const char* kLibraryPath = "DYLD_LIBRARY_PATH";
#else
		constexpr const char* kLibraryPath = "LD_LIBRARY_PATH";
#endif

		// This program, and the arguments it was started with.
		std::string thisExecutable()
		{
#ifdef __APPLE__
			uint32_t size = 0;
			_NSGetExecutablePath(nullptr, &size);
			std::string path(size, '\0');
			if (_NSGetExecutablePath(path.data(), &size) != 0)
				return {};
			path.resize(std::strlen(path.c_str()));
			std::error_code ec;
			const std::filesystem::path real = std::filesystem::canonical(path, ec);
			return ec ? path : real.string();
#else
			return "/proc/self/exe";
#endif
		}

		std::vector<std::string> thisArguments()
		{
			std::vector<std::string> args;
#ifdef __APPLE__
			char** argv = *_NSGetArgv();
			for (int i = 0; i < *_NSGetArgc(); ++i)
				args.push_back(argv[i]);
#else
			std::ifstream cmdline("/proc/self/cmdline", std::ios::binary);
			const std::string all((std::istreambuf_iterator<char>(cmdline)), std::istreambuf_iterator<char>());
			for (size_t at = 0; at < all.size();)
			{
				const size_t end = all.find('\0', at);
				args.push_back(all.substr(at, end - at));
				at = end == std::string::npos ? all.size() : end + 1;
			}
#endif
			return args;
		}
	}

	std::filesystem::path modGameCoreFile(const std::filesystem::path& modAssets) { return modAssets / OC4_GAME_CORE_FILE; }

	void useModGameCore(const std::filesystem::path& modAssets)
	{
		namespace fs = std::filesystem;
		const fs::path own = modGameCoreFile(modAssets);
		std::error_code ec;
		if (!fs::is_regular_file(own, ec) || sameFile(own, runningGameCore()))
			return;
		// (once: a second start that still has another core says so rather than looping)
		if (std::getenv("OC4_MOD_GAME_CORE"))
		{
			std::fprintf(stderr, "[oc4core] the mod's game core (%s) is not the one running (%s): the system did not take it\n",
				own.string().c_str(), runningGameCore().string().c_str());
			return;
		}
		std::vector<std::string> args = thisArguments();
		const std::string exe = thisExecutable();
		if (args.empty() || exe.empty())
		{
			std::fprintf(stderr, "[oc4core] cannot start again with the mod's game core (no program or arguments)\n");
			return;
		}
		std::vector<char*> argv;
		for (std::string& a : args)
			argv.push_back(a.data());
		argv.push_back(nullptr);
		const std::string folder = fs::absolute(modAssets, ec).string();
		const char* before = std::getenv(kLibraryPath);
		const std::string path = before && *before ? folder + ":" + before : folder;
		setenv(kLibraryPath, path.c_str(), 1);
		setenv("OC4_MOD_GAME_CORE", own.string().c_str(), 1);
		std::fflush(stdout);
		std::printf("\nthe mod's own game core: starting again with %s\n", own.string().c_str());
		std::fflush(stdout);
		execv(exe.c_str(), argv.data());
		std::fprintf(stderr, "[oc4core] cannot start again with the mod's game core (%s)\n", std::strerror(errno));
	}

	void forgetModGameCore()
	{
		const char* own = std::getenv("OC4_MOD_GAME_CORE");
		if (!own)
			return;
		// (its Assets folder, put first where libraries are looked for: taken out again)
		std::error_code ec;
		const std::string folder = std::filesystem::absolute(std::filesystem::path(own).parent_path(), ec).string();
		if (const char* path = std::getenv(kLibraryPath))
		{
			const std::string all = path;
			if (all == folder)
				unsetenv(kLibraryPath);
			else if (all.starts_with(folder + ":"))
				setenv(kLibraryPath, all.substr(folder.size() + 1).c_str(), 1);
		}
		unsetenv("OC4_MOD_GAME_CORE");
	}

	std::filesystem::path loadGameCore(const std::optional<std::filesystem::path>& modAssets)
	{
		const std::filesystem::path running = runningGameCore();
		std::error_code ec;
		if (modAssets && std::filesystem::exists(*modAssets / "CvGameCoreDLL.dll", ec) && !sameFile(running, modGameCoreFile(*modAssets)))
			std::fprintf(stderr, "[oc4core] the mod has no game core of its own for this platform (%s): running the vanilla one\n",
				OC4_GAME_CORE_FILE);
		return running;
	}

	void setGameCoreModulePaths(const std::filesystem::path&, const std::filesystem::path&) {}
}

#else

#include <windows.h>
#include <delayimp.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>

namespace oc4::host
{
	namespace
	{
		HMODULE g_gameCore = nullptr;
		HMODULE gameCore() { return g_gameCore; }

		FARPROC WINAPI delayLoadHook(unsigned notify, PDelayLoadInfo info)
		{
			return notify == dliNotePreLoadLibrary && _stricmp(info->szDll, OC4_GAME_CORE_DLL) == 0 ? reinterpret_cast<FARPROC>(g_gameCore) : nullptr;
		}

		// Points the game core's imports of the named functions at replacements.
		template <size_t N>
		void patchImports(HMODULE module, const char* const (&names)[N], const void* const (&replacements)[N])
		{
			auto* base = reinterpret_cast<BYTE*>(module);
			if (!base)
				return;
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
			const IMAGE_DATA_DIRECTORY& imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
			if (!imports.Size)
				return;
			for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); dll->Name; ++dll)
			{
				const auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
				auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk);
				for (; name->u1.AddressOfData; ++name, ++slot)
				{
					if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal))
						continue;
					const char* fn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name;
					const auto it = std::find_if(std::begin(names), std::end(names), [&](const char* n) { return std::strcmp(n, fn) == 0; });
					if (it == std::end(names))
						continue;
					DWORD protect = 0;
					VirtualProtect(&slot->u1.Function, sizeof(slot->u1.Function), PAGE_READWRITE, &protect);
					slot->u1.Function = reinterpret_cast<ULONG_PTR>(replacements[it - std::begin(names)]);
					VirtualProtect(&slot->u1.Function, sizeof(slot->u1.Function), protect, &protect);
				}
			}
		}

		// ---------------------------------------------------------------- message boxes
		int answer(UINT type)
		{
			static const int buttons[][3] = {
				{ IDOK, IDOK, IDOK },             // MB_OK
				{ IDOK, IDCANCEL, IDCANCEL },     // MB_OKCANCEL
				{ IDIGNORE, IDIGNORE, IDIGNORE }, // MB_ABORTRETRYIGNORE: carry on
				{ IDYES, IDNO, IDCANCEL },        // MB_YESNOCANCEL
				{ IDYES, IDNO, IDNO },            // MB_YESNO
				{ IDRETRY, IDCANCEL, IDCANCEL },  // MB_RETRYCANCEL
			};
			const UINT kind = type & MB_TYPEMASK, button = (type & MB_DEFMASK) >> 8;
			return kind < std::size(buttons) && button < 3 ? buttons[kind][button] : IDOK;
		}

		int WINAPI messageBoxA(HWND, LPCSTR text, LPCSTR caption, UINT type)
		{
			std::fprintf(stderr, "[oc4core] game core message box \"%s\": %s\n", caption ? caption : "", text ? text : "");
			return answer(type);
		}

		int WINAPI messageBoxW(HWND, LPCWSTR text, LPCWSTR caption, UINT type)
		{
			std::fprintf(stderr, "[oc4core] game core message box \"%ls\": %ls\n", caption ? caption : L"", text ? text : L"");
			return answer(type);
		}

		LPTOP_LEVEL_EXCEPTION_FILTER WINAPI setUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER) { return nullptr; }

		// ---------------------------------------------------------------- module paths
		std::wstring g_exePath, g_gameCorePath;
		std::string g_exePathA, g_gameCorePathA;

		template <class Char>
		DWORD copyPath(const std::basic_string<Char>& path, Char* buffer, DWORD size)
		{
			// GetModuleFileName's contract: truncate with a terminator and report the size.
			if (size == 0)
			{
				SetLastError(ERROR_INSUFFICIENT_BUFFER);
				return 0;
			}
			const DWORD n = std::min<DWORD>(static_cast<DWORD>(path.size()), size - 1);
			std::copy_n(path.data(), n, buffer);
			buffer[n] = 0;
			if (path.size() >= size)
			{
				SetLastError(ERROR_INSUFFICIENT_BUFFER);
				return size;
			}
			SetLastError(ERROR_SUCCESS);
			return n;
		}

		bool isExe(HMODULE module) { return module == nullptr || module == GetModuleHandleW(nullptr); }

		DWORD WINAPI getModuleFileNameA(HMODULE module, LPSTR buffer, DWORD size)
		{
			if (isExe(module))
				return copyPath(g_exePathA, buffer, size);
			if (module == gameCore())
				return copyPath(g_gameCorePathA, buffer, size);
			return GetModuleFileNameA(module, buffer, size);
		}

		DWORD WINAPI getModuleFileNameW(HMODULE module, LPWSTR buffer, DWORD size)
		{
			if (isExe(module))
				return copyPath(g_exePath, buffer, size);
			if (module == gameCore())
				return copyPath(g_gameCorePath, buffer, size);
			return GetModuleFileNameW(module, buffer, size);
		}

		std::string narrow(const std::wstring& s)
		{
			const int n = WideCharToMultiByte(CP_ACP, 0, s.c_str(), int(s.size()), nullptr, 0, nullptr, nullptr);
			std::string out(size_t(n), '\0');
			WideCharToMultiByte(CP_ACP, 0, s.c_str(), int(s.size()), out.data(), n, nullptr, nullptr);
			return out;
		}
	}

	namespace
	{
		UINT WINAPI getACP() { return 1252; }

		// What the executable imports from the game core that it does not export (a delay-loaded name would fail at its first call).
		std::string missingExports(HMODULE core)
		{
			auto* base = reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
			const IMAGE_DATA_DIRECTORY& delayed = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
			std::string missing;
			for (auto* dll = reinterpret_cast<const IMAGE_DELAYLOAD_DESCRIPTOR*>(base + delayed.VirtualAddress); delayed.Size && dll->DllNameRVA; ++dll)
			{
				if (_stricmp(reinterpret_cast<const char*>(base + dll->DllNameRVA), OC4_GAME_CORE_DLL) != 0)
					continue;
				for (auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->ImportNameTableRVA); name->u1.AddressOfData; ++name)
				{
					const char* fn = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name;
					if (!IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) && !GetProcAddress(core, fn))
						missing += std::string("\n  ") + fn;
				}
			}
			return missing;
		}
	}

	std::filesystem::path loadGameCore(const std::optional<std::filesystem::path>& modAssets)
	{
		namespace fs = std::filesystem;
		const fs::path name = OC4_GAME_CORE_DLL;
		wchar_t exe[MAX_PATH]{};
		GetModuleFileNameW(nullptr, exe, MAX_PATH);
		fs::path file = fs::path(exe).parent_path() / name;
		if (std::error_code ec; modAssets && fs::is_regular_file(*modAssets / name, ec))
			file = fs::absolute(*modAssets / name, ec);
		g_gameCore = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
		if (!g_gameCore)
			throw std::runtime_error("cannot load the game core " + file.string() + " (error " + std::to_string(GetLastError()) + ")");
		if (const std::string missing = missingExports(g_gameCore); !missing.empty())
			throw std::runtime_error("the game core " + file.string() + " does not export what the engine uses:" + missing);

		static const char* const names[] = { "MessageBoxA", "MessageBoxW", "SetUnhandledExceptionFilter", "GetACP" };
		static const void* const replacements[] = { reinterpret_cast<const void*>(&messageBoxA), reinterpret_cast<const void*>(&messageBoxW),
			reinterpret_cast<const void*>(&setUnhandledExceptionFilter), reinterpret_cast<const void*>(&getACP) };
		patchImports(g_gameCore, names, replacements);
		return file;
	}

	void setGameCoreModulePaths(const std::filesystem::path& exe, const std::filesystem::path& gameCoreDll)
	{
		g_exePath = exe.lexically_normal().make_preferred().wstring();
		g_gameCorePath = gameCoreDll.lexically_normal().make_preferred().wstring();
		g_exePathA = narrow(g_exePath);
		g_gameCorePathA = narrow(g_gameCorePath);
		static const char* const names[] = { "GetModuleFileNameA", "GetModuleFileNameW" };
		static const void* const replacements[] = { reinterpret_cast<const void*>(&getModuleFileNameA),
			reinterpret_cast<const void*>(&getModuleFileNameW) };
		patchImports(gameCore(), names, replacements);
	}

	std::filesystem::path modGameCoreFile(const std::filesystem::path& modAssets) { return modAssets / OC4_GAME_CORE_DLL; }

	void useModGameCore(const std::filesystem::path&) {}
	void forgetModGameCore() {}
}

extern "C" const PfnDliHook __pfnDliNotifyHook2 = oc4::host::delayLoadHook;

#endif
