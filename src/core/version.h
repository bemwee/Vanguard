// version.h - the one place the version number lives. The build puts a marker with this number into Vanguard.exe, so the
// owner panel can read the version straight from the file it publishes (no typing, no mismatch) and the updater can check it.
#pragma once
#include <string>

#define VG_VERSION "12.0.0"

namespace vg {

extern const char* const kVersion;                              // "12.0.0"
/// "VG-VER-MARK<12.0.0>" is stored in the exe; the app touches it at start so the linker keeps it.
const char* versionMarker();
/// the version stored in a program file ("" if there is none, or more than one different one)
std::string findVersionMarker(const std::string& bytes);
/// "v12.0.1" / "12.0.1" -> {12,0,1}; false when it is not a plain three-number version
bool parseVersion(const std::string& text, int out[3]);
/// -1 / 0 / 1 (compares like version numbers, not like text)
int compareVersions(const std::string& a, const std::string& b);

}  // namespace vg
