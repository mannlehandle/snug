#pragma once

#include <string>
#include <string_view>

// The version as people see it. Snug's full version starts with the CrossPoint version it is built
// on, for the update check: "2.1.0+snug.0.11" reads "Snug 0.11". Any other is shown as it is.
inline std::string versionName(const std::string_view version) {
  constexpr std::string_view MARK = "+snug.";
  const size_t mark = version.find(MARK);
  if (mark == std::string_view::npos) return std::string(version);
  return "Snug " + std::string(version.substr(mark + MARK.size()));
}
