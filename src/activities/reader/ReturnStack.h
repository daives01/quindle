#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

// The places Back returns to: where a link was followed, and where the reader jumped from.
class ReturnStack {
 public:
  struct Place {
    int spineIndex = 0;
    int page = 0;
    std::optional<uint32_t> offset;  // visible text offset; survives a new layout
    int percent = -1;                // of the book; -1 = unknown
    bool jump = false;
  };
  static constexpr int CAPACITY = 3;
  // Reading on this many pages after a jump means the reader has settled there.
  static constexpr int JUMP_EXPIRES_AFTER_TURNS = 10;

  // A second jump with no page turned in between keeps the first place: hunting for a chapter
  // must not lose the page the hunt began on.
  void push(const Place& place) {
    if (place.jump && depth > 0 && places[depth - 1].jump && turns == 0) return;
    if (depth == CAPACITY) {
      std::copy(places + 1, places + CAPACITY, places);
      --depth;
    }
    places[depth++] = place;
    turns = 0;
  }

  std::optional<Place> pop() {
    if (depth == 0) return std::nullopt;
    turns = 0;
    return places[--depth];
  }

  void noteTurn() {
    if (depth == 0 || !places[depth - 1].jump || ++turns < JUMP_EXPIRES_AFTER_TURNS) return;
    depth = static_cast<int>(std::remove_if(places, places + depth, [](const Place& p) { return p.jump; }) - places);
    turns = 0;
  }

  int size() const { return depth; }
  bool empty() const { return depth == 0; }
  const Place& operator[](const int index) const { return places[index]; }
  const Place& top() const { return places[depth - 1]; }

 private:
  Place places[CAPACITY];
  int depth = 0;
  int turns = 0;  // since the last push or pop
};
