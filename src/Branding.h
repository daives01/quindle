#pragma once

// The name and version users see. Protocol identifiers (sync, plugins, Calibre discovery) keep
// their upstream values, and CROSSPOINT_VERSION stays the upstream base that plugins check.
namespace branding {
inline constexpr char NAME[] = "Quindle";
inline constexpr char VERSION[] = "0.2.3";
// Updates come from this repository's latest release: tag "<version>", file "quindle-<version>-<board>.bin".
inline constexpr char RELEASE_URL[] = "https://api.github.com/repos/daives01/quindle/releases/latest";
inline constexpr char HOTSPOT_SSID[] = "Quindle";
inline constexpr char HOSTNAME[] = "quindle";
}  // namespace branding
