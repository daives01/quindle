#pragma once
#ifdef READER_PUZZLES
#include <atomic>
#include <string>
#include <string_view>

#include "PuzzleSource.h"
#include "activities/Activity.h"
#include "components/themes/BaseTheme.h"

class PuzzleActivity final : public Activity {
 public:
  static constexpr size_t MAX_STEM = 32;
  // resume skips the menu and shows the board, for waking up in a game.
  PuzzleActivity(GfxRenderer& r, MappedInputManager& m, const char* file, bool resume = false);
  void onEnter() override;
  void onExit() override;
  bool handleHomeGesture() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
  std::string openApp() const override;

 private:
  PuzzleVM game;
  char save[sizeof("/Apps/..lua.save") + MAX_STEM]{};
  char title[MAX_STEM + 1]{};
  enum class SaveSource : uint8_t { New, Primary, Backup, ReplaceFailed };
  SaveSource source = SaveSource::New;
  const bool resume;
  bool menu = false;  // choosing a level
  // Fast refreshes leave faint marks, so a new board and every CLEAN_EVERY-th draw get a slower, cleaner one.
  static constexpr int CLEAN_EVERY = 40;
  int drawsUntilClean = CLEAN_EVERY;
  unsigned long lastStep = 0;
  // Playing seconds since the last call. Long breaks count as MAX_PAUSE.
  static constexpr unsigned long MAX_PAUSE = 300;
  int takeSeconds();
  void passTime();
  bool saveBeforeLeaving();
  bool ready = false, dirty = false, saveFailed = false;
  // Records after the "-- data" line of the app, all the same length.
  PuzzleSource app;
  bool leaving = false;
  struct Board {
    int x, y, pitch;
    int messageY, toolsY;
    int wordHeight;
  };
  Board board() const;
  struct Level {
    std::string_view name, progress;
    bool current;
  };
  // Takes the next level off the front of rest.
  static Level nextLevel(std::string_view& rest);
  Rect levelRow(int index) const;
  void drawMenu();
  bool loadApp();
  static size_t readRecord(void* context, int n, char* dst, size_t capacity);
  // A row of tools is words when split by "|" or marked by "*", otherwise single characters.
  static bool isWords(std::string_view row);
  static int buttonCount(std::string_view row);
  // Takes the next button off a row of characters. A "~" before one makes it gray.
  static std::string_view nextCharacter(std::string_view& row, bool& gray);
  // Which button of a row a tap at x falls on, or -1.
  static int buttonAt(std::string_view row, int x, int width);
  void drawButtons(std::string_view row, int x, int y, int width, int height, int font);
  // The key of the button at a point and its text, or 0.
  int toolAt(std::string_view tools, const Board& g, int x, int y, std::string_view& label) const;
  // Taps made during a refresh wait here, since the render lock is held until it ends.
  struct Tap {
    int x, y;
    char tools[sizeof(PuzzleVM::Frame::tools)];  // the buttons on screen at the time
  };
  static constexpr int MAX_TAPS = 8;
  Tap taps[MAX_TAPS]{};
  int tapCount = 0;
  std::atomic<bool> painted{false};  // the screen shows the current state
  bool newScreen = true;             // the menu or another board is not on screen yet
  char shownTools[sizeof(PuzzleVM::Frame::tools)]{};
  void syncShown();
  void addTap(int x, int y);
  bool applyTaps();
  int keyAt(const Board& g, const Tap& tap) const;
  void drawCells(const Board& g);
  void drawPiece(int x, int y, int size, char piece);
  void drawClues(const Board& g);
  void drawNotes(int x, int y, int size, uint16_t notes, bool black);
  bool persist();
};
#endif
