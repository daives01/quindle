#pragma once

#include <string>

class GfxRenderer;

namespace library {
struct BuildStats;
}

// Where books live: SETTINGS.booksFolder, or anywhere on the card when it is empty.
namespace booksfolder {

// "books/" -> "/books". Empty for the whole card.
std::string normalize(std::string folder);

// Saves the folder and creates it. False, with nothing changed, when it cannot hold books.
bool set(const std::string& folder);

// Folder for a new book, without a trailing slash; created when missing.
std::string forNewBooks();

// Rebuilds the Library index from the folder. A popup counts the books. Call it with the RenderLock held.
bool buildIndex(GfxRenderer& renderer, library::BuildStats& stats);

}  // namespace booksfolder
