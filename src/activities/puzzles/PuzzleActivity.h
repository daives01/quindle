#pragma once
#ifdef READER_PUZZLES
#include <string>
#include <string_view>

#include "PuzzleVM.h"
#include "activities/Activity.h"
#include "components/themes/BaseTheme.h"

class PuzzleActivity final : public Activity {
 public:
  static constexpr size_t MAX_STEM = 32;
  // resume skips the menu and shows the board, for waking up in a game.
  PuzzleActivity(GfxRenderer& r, MappedInputManager& m, const char* file, bool resume = false);
  void onEnter() override;
  void onExit() override;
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
  int drawsUntilClean = 0;
  unsigned long lastStep = 0;
  // Playing seconds since the last call. Long breaks count as MAX_PAUSE.
  static constexpr unsigned long MAX_PAUSE = 300;
  int takeSeconds();
  void passTime();
  bool ready = false, dirty = false, saveFailed = false;
  // Records after the "-- data" line of the app, all the same length.
  size_t dataStart = 0, recordStride = 0;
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
  // Which button of a row a tap at x falls on, or -1.
  static int buttonAt(std::string_view row, int x, int width);
  void drawButtons(std::string_view row, int x, int y, int width, int height, int font);
  int keyAt(const Board& g, int x, int y) const;
  void drawCells(const Board& g);
  void drawPiece(int x, int y, int size, char piece);
  void drawClues(const Board& g);
  void drawNotes(int x, int y, int size, uint16_t notes, bool black);
  bool persist();
};
#endif
