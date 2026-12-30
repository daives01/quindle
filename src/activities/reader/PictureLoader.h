#pragma once

#include <Epub.h>
#include <Epub/Page.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>

#include "util/BackgroundTask.h"

class GfxRenderer;

// Decodes the pictures of a book while its pages stay readable. All calls need the render lock, except stop().
class PictureLoader {
 public:
  enum class State {
    Ready,        // every picture is on the card, apart from those that cannot be shown
    Coming,       // takeFinished() tells when to ask again
    Unavailable,  // no memory to decode beside the reader
  };

  ~PictureLoader() { stop(); }

  // Starts on the page's next missing picture unless one is being decoded already.
  State prepare(const Page& page, const std::string& bookPath, const GfxRenderer& screen, int xOffset, int yOffset);
  // True once after each picture.
  bool takeFinished();
  // Lets pictures that failed be tried again.
  void retryFailed() { failed.fill(0); }
  // Drops the picture being decoded and closes the book.
  void stop();

  // The whole picture file, or null when there is no room to decode it from memory.
  static uint8_t* load(const Epub& book, const char* src, size_t* size, const std::atomic<bool>* cancelled = nullptr);

 private:
  void settle();
  bool decode();

  std::unique_ptr<Epub> book;  // the worker's own: the reader's is in use meanwhile
  std::string bookPath;
  ImageBlock::Picture picture;
  int orientation = 0;
  bool started = false;
  bool finished = false;
  bool succeeded = false;
  std::array<size_t, 16> failed{};
  size_t nextFailed = 0;
  std::atomic<bool> cancelled{false};
  BackgroundTask task;  // last: it stops before anything it uses goes away
};
