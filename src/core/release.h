#pragma once

#include <string>

namespace hvr {

// The release in the server plugin's "HELLO hytale-vr-plugin 1 <release>".
// False for any other line. Plugins from before 1.0 don't say theirs: "older".
inline bool read_plugin_release(const std::string& line, std::string& release) {
    const std::string hello = "HELLO hytale-vr-plugin ";
    if (line.rfind(hello, 0) != 0) return false;
    const size_t protocol_end = line.find(' ', hello.size());
    release = protocol_end == std::string::npos ? "" : line.substr(protocol_end + 1);
    while (!release.empty() && (release.back() == ' ' || release.back() == '\r')) release.pop_back();
    if (release.empty()) release = "older";
    return true;
}

// What to tell the player when mod and plugin differ, or nothing.
inline std::string release_mismatch(const std::string& mod, const std::string& plugin) {
    if (plugin.empty() || plugin == mod) return {};
    return "The world's server plugin is from " +
           (plugin == "older" ? std::string("a version before 1.0") : "Hytale VR " + plugin) + " and yours is " + mod +
           ". Some things won't work until both are the same.";
}

}  // namespace hvr
