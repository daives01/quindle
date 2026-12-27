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
  std::vector<uint64_t> refreshes;
  size_t planeBytes = 0;
  int textPages = 0;
};

static Session run(const BoardConfig::DisplayController controller, const unsigned seed, const bool atOnce) {
  panel.reset(controller == BoardConfig::DisplayController::UC8279, seed % 2);
  panel.recordsOnly = true;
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
      screen.displayBufferAsync(anyMode());
      screen.waitRefreshComplete();
    } else if (kind == 15) {
      draw();
      screen.displayBuffer(anyMode());
      if (screen.beginTyping()) {
        for (int i = pick(6); i >= 0; i--) {
          if (pick(2)) draw();
          screen.typingPass();
        }
      }
    } else if (kind == 16) {
      // An image page.
      draw();
      if (screen.displayGrayscaleBase(HalDisplay::GrayscaleMode::Absolute, anyMode())) {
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
  session.refreshes = panel.seen;
  session.planeBytes = panel.planeBytes;
  return session;
}

int main(int argc, char** argv) {
  const unsigned sessions = argc > 1 ? atoi(argv[1]) : 40;
  using Controller = BoardConfig::DisplayController;
  for (const auto controller : {Controller::UC8279, Controller::UC8179}) {
    size_t saved = 0;
    int pages = 0;
    for (unsigned seed = 1; seed <= sessions; seed++) {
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
