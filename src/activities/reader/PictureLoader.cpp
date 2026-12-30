#include "PictureLoader.h"

#include <Arduino.h>
#include <Epub/converters/ImageDecoderFactory.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalMemory.h>
#include <HalPowerManager.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <functional>
#include <utility>

namespace {
// The task's stack, the decoder and what drawing pages needs meanwhile.
constexpr size_t MIN_FREE_HEAP = 64 * 1024;

size_t nameOf(const std::string& path) { return std::hash<std::string>{}(path) | 1; }  // 0 marks a free place
}  // namespace

uint8_t* PictureLoader::load(const Epub& book, const char* src, size_t* size, const std::atomic<bool>* cancelled) {
  // Leaves room for the decoder and the pages drawn ahead.
  if (!book.getItemSize(src, size) || *size == 0 || *size > HalMemory::getPsramHeap().largestBlockBytes / 3) {
    return nullptr;
  }
  // The PNG or JPEG decoder needs internal RAM, of which a small image takes up to 4 KB.
  if (ESP.getFreeHeap() < (FsHelpers::hasPngExtension(std::string_view(src)) ? 64 : 40) * 1024) return nullptr;
  return book.readItemContentsToBytes(src, size, false, cancelled);
}

PictureLoader::State PictureLoader::prepare(const Page& page, const std::string& path, const GfxRenderer& screen,
                                            const int xOffset, const int yOffset) {
  settle();
  for (const auto& element : page.elements) {
    if (element->getTag() != TAG_PageImage) continue;
    const auto& block = static_cast<const PageImage&>(*element).getImageBlock();
    if (block.hasValidCache()) continue;
    auto next = block.picture(element->xPos + xOffset, element->yPos + yOffset);
    const size_t name = nameOf(next.imagePath);
    if (std::find(failed.begin(), failed.end(), name) != failed.end()) continue;
    if (started) return State::Coming;
    // Made here, since the reader also asks for decoders.
    if (ESP.getFreeHeap() < MIN_FREE_HEAP || !ImageDecoderFactory::getDecoder(next.imagePath)) {
      return State::Unavailable;
    }
    bookPath = path;
    picture = std::move(next);
    orientation = screen.getOrientation();
    succeeded = false;
    cancelled = false;
    started = task.start([this] { succeeded = decode(); });
    return started ? State::Coming : State::Unavailable;
  }
  return State::Ready;
}

void PictureLoader::settle() {
  if (!started || task.running()) return;
  started = false;
  finished = true;
  if (!succeeded) failed[nextFailed++ % failed.size()] = nameOf(picture.imagePath);
}

bool PictureLoader::takeFinished() {
  settle();
  return std::exchange(finished, false);
}

void PictureLoader::stop() {
  cancelled = true;
  task.stop();
  started = finished = false;
  book.reset();
}

bool PictureLoader::decode() {
#ifndef SIMULATOR
  vTaskPrioritySet(nullptr, tskIDLE_PRIORITY);  // turning a page comes first
#endif
  HalPowerManager::Lock fullSpeed;
  if (!book) {
    book = makeUniqueNoThrow<Epub>(bookPath, "/.crosspoint");
    if (!book || !book->openProtection()) {
      LOG_ERR("PIC", "Could not open the book for pictures");
      book.reset();
      return false;
    }
  }
  // The decoders draw as well as save, so give them something other than the screen.
  const auto canvas = makeUniqueNoThrow<GfxRenderer>(display);
  if (!canvas) return false;
  const int rows = canvas->getDisplayHeight();
  const auto pixels = HalMemory::allocatePsram(static_cast<size_t>(canvas->getDisplayWidthBytes()) * rows);
  if (!pixels) return false;
  canvas->setOrientation(static_cast<GfxRenderer::Orientation>(orientation));
  canvas->beginStripTarget(pixels.get(), 0, rows);

  const ImageBlock::Source source{this,
                                  [](void* ctx, const char* src, const char* dest) {
                                    const auto& self = *static_cast<PictureLoader*>(ctx);
                                    return !self.cancelled && self.book->extractItemToFile(src, dest);
                                  },
                                  [](void* ctx, const char* src, size_t* size) {
                                    const auto& self = *static_cast<PictureLoader*>(ctx);
                                    return load(*self.book, src, size, &self.cancelled);
                                  }};
  return ImageBlock::savePicture(*canvas, picture, source, cancelled);
}
