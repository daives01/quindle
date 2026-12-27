#pragma once
#include <cstddef>
#include <string>
#include <vector>

// The pictures for the sleep screen: /sleep.bmp and the BMP files in /.sleep and /sleep.
namespace sleep_pictures {
inline constexpr size_t MAX_LISTED = 100;
// Full paths, sorted by name.
std::vector<std::string> list();
// The file name as people read it: "My_photo.bmp" is "My photo".
std::string label(const std::string& path);
// Always shows this picture; an empty path picks a random one each time.
void choose(const std::string& path);
}  // namespace sleep_pictures
