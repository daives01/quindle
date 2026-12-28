#pragma once

#include <cstdint>
#include <string>

class HalFile;

// Cover thumbnails of books on the card, made once per height and kept in each book's cache.
namespace book_covers {

// The indexed overload avoids opening EPUB files during layout.
std::string thumbTemplate(const std::string& bookPath);
std::string thumbTemplate(const std::string& bookPath, uint32_t size, uint32_t modified);

enum class State { Ready, Missing, None, Unchecked };
// None: this book will not get a cover. Missing: makeThumb() may still make one.
State thumbState(const std::string& bookPath, int height);

State resolvedState(const std::string& bookPath, const std::string& thumbPath, HalFile* opened = nullptr);
bool makeThumb(const std::string& bookPath, int height, std::string* generatedTemplate = nullptr);

}  // namespace book_covers
