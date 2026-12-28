// A page turn leaves out sending the shown page back to the controller. Every refresh must still
// reach the panel exactly as it would have.
#include <HalDisplay.h>

#include <cstdio>
#include <random>

#define CHECK(condition)                                     \
  do {                                                       \
    if (!(condition)) {                                      \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
      exit(1);                                               \
    }                                                        \
  } while (0)

using Planes = std::vector<uint8_t>;

struct Session {
  std::vector<Planes> refreshes;
  size_t planeBytes = 0;
  int textPages = 0;
};

static Session run(const BoardConfig::DisplayController controller, const unsigned seed, const bool atOnce) {
  panel.reset(controller == BoardConfig::DisplayController::UC8279, seed % 2, true);
  BoardConfig::ACTIVE.displayController = controller;
  std::mt19937 rng(seed);
  const auto pick = [&rng](const int limit) { return static_cast<int>(rng() % limit); };
  Session session;
  // The driver is one object for the life of the program, as on the device; begin() resets it.
  auto hal = std::make_unique<HalDisplay>();
  auto& screen = *hal;
  screen.begin(true);
  const auto draw = [&] {
    uint8_t* frame = screen.getFrameBuffer();
    memset(frame, 0xFF, 48000);
    for (int i = pick(40); i >= 0; i--) memset(frame + pick(47000), pick(256), 1 + pick(900));
  };
  const auto anyMode = [&] { return pick(6) ? HalDisplay::FAST_REFRESH : HalDisplay::HALF_REFRESH; };
  Planes low(48000), high(48000);

  for (int step = 0; step < 60; step++) {
    const int kind = pick(20);
    if (kind < 11) {
      draw();
      screen.setReaderRefresh(true);
      const uint8_t* frame = screen.getFrameBuffer();
      for (size_t i = 0; i < low.size(); i++) {
        high[i] = static_cast<uint8_t>(~frame[i] & rng());
        low[i] = static_cast<uint8_t>(high[i] & rng());
      }
      const bool skipsGrays = pick(12) == 0;  // no memory for them
      if (!skipsGrays && pick(8)) screen.promiseGrays();
      if (pick(4)) {
        screen.displayGrayscaleBase(anyMode(), false);
      } else {
        screen.displayGrayscaleBase(HalDisplay::GrayscaleMode::Overlay, anyMode(), false);
      }
      if (!skipsGrays) {
        screen.writeGrayscalePlaneStrip(true, low.data(), 0, 480);
        screen.writeGrayscalePlaneStrip(false, high.data(), 0, 480);
        screen.displayGrayBuffer(pick(10) == 0);
        session.textPages++;
      }
      screen.cleanupGrayscaleBuffers(screen.getFrameBuffer());
      if (atOnce) screen.restoreBaseline();
      if (pick(3) == 0) screen.waitRefreshComplete();
      screen.setReaderRefresh(false);
    } else if (kind < 13) {
      draw();
      screen.setReaderRefresh(pick(2));
      screen.displayBuffer(anyMode(), pick(8) == 0);
      screen.setReaderRefresh(false);
    } else if (kind == 13) {
      draw();
      screen.displayWindow(8 * pick(40), pick(200), 8 * (2 + pick(40)), 1 + pick(200), false);
    } else if (kind == 14) {
      draw();
      const bool deferred = screen.supportsAsyncRefresh();
      screen.displayBufferAsync(anyMode());
      screen.waitRefreshComplete();
      if (atOnce && deferred) {
        // Reader overlays rely on displayFinish alone to seed the next differential.
        const auto baseline = panel.oldPlane;
        screen.cleanupGrayscaleBuffers(screen.getFrameBuffer());
        CHECK(panel.oldPlane == baseline);
      }
    } else if (kind == 15) {
      draw();
      screen.setReaderRefresh(pick(2));
      screen.displayBuffer(anyMode());
      screen.setReaderRefresh(false);
      if (screen.beginTyping()) {
        for (int i = pick(6); i >= 0; i--) {
          if (pick(2)) draw();
          screen.typingPass();
        }
      }
    } else if (kind == 16) {
      // An image page.
      draw();
      const auto mode = pick(2) ? HalDisplay::GrayscaleMode::Direct : HalDisplay::GrayscaleMode::Absolute;
      if (!screen.displayGrayscaleBase(mode, anyMode())) {
      } else if (pick(5) == 0) {
        screen.cleanupGrayscaleBuffers(nullptr);  // given up
      } else {
        screen.writeGrayscalePlaneStrip(true, low.data(), 0, 480);
        screen.writeGrayscalePlaneStrip(false, high.data(), 0, 480);
        screen.displayGrayBuffer();
        screen.cleanupGrayscaleBuffers(screen.getFrameBuffer());
        if (atOnce) screen.restoreBaseline();
      }
    } else if (kind == 17) {
      screen.setInverted(pick(4) == 0);
    } else if (kind == 18) {
      uint32_t size;
      if (screen.lendFrameBufferStorage(&size)) screen.returnFrameBufferStorage();
    } else {
      screen.restoreBaseline();  // the reader does this while idle
    }
  }
  screen.setInverted(false);
  draw();
  screen.displayBuffer(HalDisplay::HALF_REFRESH);
  screen.deepSleep();
  session.refreshes = std::move(panel.seen);
  session.planeBytes = panel.planeBytes;
  return session;
}

// A menu over a book page must not flash the panel. The screen that replaces the book must.
static void menuOverPage(const BoardConfig::DisplayController controller) {
  panel.reset(controller == BoardConfig::DisplayController::UC8279, false, true);
  BoardConfig::ACTIVE.displayController = controller;
  auto screen = std::make_unique<HalDisplay>();
  screen->begin(true);
  const auto flashes = [&](const bool reading, const bool async) {
    memset(screen->getFrameBuffer() + 1000, reading ? 0 : 0xF0, 4000);
    const size_t before = panel.seen.size();
    screen->setReaderRefresh(reading);
    if (async) {
      screen->displayBufferAsync(HalDisplay::FAST_REFRESH);
      screen->waitRefreshComplete();
    } else {
      screen->displayBuffer(HalDisplay::FAST_REFRESH);
    }
    screen->setReaderRefresh(false);
    CHECK(panel.seen.size() == before + 1);
    return panel.seen.back().back() == 0;  // not a partial refresh
  };
  memset(screen->getFrameBuffer(), 0xFF, 48000);
  screen->displayBuffer(HalDisplay::HALF_REFRESH);
  const Planes grays(48000, 0x11);
  for (int page = 0; page < 2; page++) {
    screen->setReaderRefresh(true);
    memset(screen->getFrameBuffer() + 9000, 0x33, 9000);
    screen->displayGrayscaleBase(HalDisplay::FAST_REFRESH, false);
    screen->writeGrayscalePlaneStrip(true, grays.data(), 0, 480);
    screen->writeGrayscalePlaneStrip(false, grays.data(), 0, 480);
    screen->displayGrayBuffer();
    screen->cleanupGrayscaleBuffers(screen->getFrameBuffer());
    screen->setReaderRefresh(false);
    CHECK(screen->showsTextGrays());
    if (page == 0) {
      CHECK(!flashes(true, false));  // the menu opens
      CHECK(!screen->showsTextGrays());
      CHECK(!flashes(true, true));  // and moves its cursor
    }
    CHECK(flashes(false, page));  // Home
    CHECK(!flashes(false, false));
  }
  screen->deepSleep();
}

int main(int argc, char** argv) {
  const unsigned sessions = argc > 1 ? atoi(argv[1]) : 40;
  const unsigned first = argc > 2 ? atoi(argv[2]) : 1;
  using Controller = BoardConfig::DisplayController;
  for (const auto controller : {Controller::UC8279, Controller::UC8179}) {
    menuOverPage(controller);
    size_t saved = 0;
    int pages = 0;
    for (unsigned seed = first; seed < first + sessions; seed++) {
      const Session usual = run(controller, seed, true);
      const Session quick = run(controller, seed, false);
      CHECK(!usual.refreshes.empty());
      if (usual.refreshes != quick.refreshes) {
        size_t at = 0;
        while (at < usual.refreshes.size() && at < quick.refreshes.size() && usual.refreshes[at] == quick.refreshes[at])
          at++;
        printf("seed %u: refresh %zu of %zu differs\n", seed, at, usual.refreshes.size());
        return 1;
      }
      saved += usual.planeBytes - quick.planeBytes;
      pages += quick.textPages;
    }
    CHECK(pages > 20 * static_cast<int>(sessions));
    CHECK((saved > 0) == (controller == Controller::UC8279));
    printf("%d text pages, %zu KB less to send\n", pages, saved / 1024);
  }
  puts("page refresh passed");
}
