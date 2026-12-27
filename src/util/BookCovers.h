#pragma once

#include <string>

// Cover thumbnails of books on the card, made once per height and kept in each book's cache.
namespace book_covers {

// The thumbnail path with a height placeholder (see UITheme::getCoverThumbPath). Empty when the
// book has no cover or making it already failed since boot. Reads nothing from the book.
std::string thumbTemplate(const std::string& bookPath);

enum class State { Ready, Missing, None };
// None: this book will not get a cover. Missing: makeThumb() may still make one.
State thumbState(const std::string& bookPath, int height);

// Slow: unpacks and scales the cover. A failure is remembered until the next boot.
bool makeThumb(const std::string& bookPath, int height);

}  // namespace book_covers
