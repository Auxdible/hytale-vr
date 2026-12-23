// Session log and file locations. Only opengl32.dll sits in Hytale's Client
// folder, which a Hytale update replaces. Everything else lives in
// %LOCALAPPDATA%\HytaleVR, so settings survive updates.
#pragma once

#include <string>

namespace hvr {

void paths_init(void* module);
const std::wstring& client_dir();   // folder holding HytaleClient.exe and our opengl32.dll
const std::wstring& data_dir();     // %LOCALAPPDATA%\HytaleVR
const std::wstring& log_dir();      // %LOCALAPPDATA%\HytaleVR\logs
const std::wstring& old_data_dir(); // <client>\HytaleVR, where older versions kept everything
// A file the installer puts in data_dir(), or in old_data_dir() for an older install.
std::wstring installed_file(const wchar_t* name);
bool ensure_dir(const std::wstring& path);

void log_init();
void logf(const char* format, ...);

std::string narrow(const std::wstring& text);
std::wstring widen(const std::string& text);

}  // namespace hvr
