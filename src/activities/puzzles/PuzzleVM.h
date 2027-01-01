#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
extern "C" {
#include <lauxlib.h>
}

// A chunk returns a handler and an optional layout. apps/README.md describes the format.
class PuzzleVM {
 public:
  static constexpr size_t maxSource = 8192, budget = 65536, saveSize = 1024;
  static constexpr int maxColumns = 10, maxRows = 12, maxCells = maxColumns * maxRows, firstTool = 101, leaving = 120,
                       firstLevel = 121, maxLevels = 10;
  static constexpr size_t maxRecord = 128;
  // The key of a square, from 1. Tools and levels sit between square 100 and the next ones.
  static constexpr int squareKey(int square) { return square <= 100 ? square : firstLevel + maxLevels + square - 101; }
  struct Frame {
    char message[41]{};
    char tools[48]{};
    // The menu shown first, such as "*Easy:2 of 9|Hard"; "*" marks the current level.
    char levels[320]{};
    int8_t cells[maxCells]{};
    uint8_t save[saveSize]{};
    // The numbers above each column, then left of each row.
    char clues[maxColumns + maxRows][12]{};
    // Small digits in a square, bit 0 for 1.
    uint16_t notes[maxCells]{};
  };
  struct Layout {
    int columns = 9, rows = 9;
    int box = 3;         // squares between heavy lines, 0 for none
    bool chess = false;  // a checkered board whose letters are pieces
    bool clues = false;
    bool notes = false;
  };
  // Copies data record n (from 1) to dst and returns its length, or 0 when there is none.
  using ReadRecord = size_t (*)(void* context, int n, char* dst, size_t capacity);
  Frame frame;
  Layout layout;
  ReadRecord readRecord = nullptr;
  void* recordContext = nullptr;
  bool displayChanged = false;
  bool saveChanged = false;
  // A new puzzle, inferred from changed squares unless the app says so.
  bool boardChanged = false;
  PuzzleVM() = default;
  PuzzleVM(const PuzzleVM&) = delete;
  PuzzleVM& operator=(const PuzzleVM&) = delete;
  ~PuzzleVM() { stop(); }
  size_t peak() const { return high; }
  size_t bytes() const { return used; }
  void stop() {
    if (vm) lua_close(vm);
    vm = nullptr;
  }
  bool start(const char* code, size_t n) {
    stop();
    high = 0;
    layout = Layout{};
    recordNumber = 0;
    if (!code || !n || n > maxSource) return false;
    vm = lua_newstate(allocate, this);
    if (!vm) return false;
    if (luaL_loadbufferx(vm, code, n, "puzzle", "t") != LUA_OK || !call(0, 2) || !lua_isfunction(vm, 1) ||
        !readLayout())
      return fail();
    return step(0);
  }
  // seconds is the playing time since the last step. The leaving key only passes on the time.
  bool step(int key, int seconds = 0) {
    displayChanged = saveChanged = false;
    if (!vm || key < 0 || key > squareKey(maxCells)) return false;
    lua_pushvalue(vm, 1);
    lua_pushinteger(vm, key);
    // Read-only access to the previous save. No user-controlled paths or standard libraries.
    lua_pushcfunction(vm, readSave);
    lua_pushcfunction(vm, readData);
    lua_pushinteger(vm, seconds);
    readsLeft = 8;
    if (!call(4, 7) || !text(2, frame.message, sizeof(frame.message), true) ||
        !text(3, frame.tools, sizeof(frame.tools)) || !lua_istable(vm, 4) || !lua_istable(vm, 5))
      return fail();
    if (lua_isnil(vm, 7)) {
      frame.levels[0] = 0;
    } else if (!text(7, frame.levels, sizeof(frame.levels))) {
      return fail();
    }
    int changedCells = 0;
    bool cluesChanged = false;
    if ((layout.clues && !readClues(cluesChanged)) || (layout.notes && !readNotes())) return fail();
    for (int i = 0; i < layout.columns * layout.rows; i++) {
      lua_rawgeti(vm, 4, i + 1);
      const auto v = lua_tointeger(vm, -1);
      if (!lua_isinteger(vm, -1) || v < -126 || v > 126 || v == 0 || (v > -32 && v < -9) || (v > 9 && v < 32))
        return fail();
      displayChanged |= frame.cells[i] != v;
      changedCells += frame.cells[i] != v;
      frame.cells[i] = static_cast<int8_t>(v);
      lua_pop(vm, 1);
    }
    boardChanged =
        lua_isboolean(vm, 8) ? lua_toboolean(vm, 8) : cluesChanged || 4 * changedCells >= layout.columns * layout.rows;
    // Keep the last complete save if a later frame fails validation.
    uint8_t next[saveSize];
    for (size_t i = 0; i < saveSize; i++) {
      lua_rawgeti(vm, 5, i + 1);
      const auto v = lua_tointeger(vm, -1);
      // Missing bytes are 0.
      if ((!lua_isinteger(vm, -1) && !lua_isnil(vm, -1)) || v < 0 || v > 255) return fail();
      next[i] = static_cast<uint8_t>(v);
      lua_pop(vm, 1);
    }
    saveChanged = memcmp(next, frame.save, saveSize) != 0;
    if (saveChanged) memcpy(frame.save, next, saveSize);
    lua_settop(vm, 1);
    return true;
  }

 private:
  lua_State* vm = nullptr;
  size_t used = 0, high = 0;
  char record[maxRecord]{};
  size_t recordLength = 0;
  int recordNumber = 0, readsLeft = 0;
  bool fail() {
    stop();
    layout = Layout{};
    return false;
  }
  static int readSave(lua_State* s) {
    void* ctx = nullptr;
    lua_getallocf(s, &ctx);
    const auto i = lua_tointeger(s, 1);
    lua_pushinteger(s, i >= 1 && i <= static_cast<int>(saveSize) ? static_cast<PuzzleVM*>(ctx)->frame.save[i - 1] : 0);
    return 1;
  }
  // data(n) is record n, data(n, i) its byte i, and data(n, i, j) its text from i to j without trailing spaces.
  static int readData(lua_State* s) {
    void* ctx = nullptr;
    lua_getallocf(s, &ctx);
    auto& self = *static_cast<PuzzleVM*>(ctx);
    const auto n = lua_tointeger(s, 1);
    if (n < 1 || !self.readRecord) return 0;
    if (self.recordNumber != n) {
      if (!self.readsLeft) interrupt(s, nullptr);
      --self.readsLeft;
      self.recordLength = self.readRecord(self.recordContext, n, self.record, sizeof(self.record));
      self.recordNumber = self.recordLength ? n : 0;
    }
    if (!self.recordLength) return 0;
    const auto length = static_cast<lua_Integer>(self.recordLength);
    const auto first = luaL_optinteger(s, 2, 1);
    if (first < 1 || first > length) return 0;
    if (lua_gettop(s) == 2) {
      lua_pushinteger(s, static_cast<uint8_t>(self.record[first - 1]));
      return 1;
    }
    auto last = luaL_optinteger(s, 3, length);
    if (last > length) last = length;
    while (last >= first && self.record[last - 1] == ' ') --last;
    lua_pushlstring(s, self.record + first - 1, last < first ? 0 : static_cast<size_t>(last - first + 1));
    return 1;
  }
  int field(const char* name, int fallback, int limit) {
    lua_getfield(vm, 2, name);
    int isInteger = 0;
    const auto v = lua_tointegerx(vm, -1, &isInteger);
    const int result = lua_isnil(vm, -1) ? fallback : isInteger && v >= 0 && v <= limit ? static_cast<int>(v) : -1;
    lua_pop(vm, 1);
    return result;
  }
  bool flag(const char* name) {
    lua_getfield(vm, 2, name);
    const bool on = lua_toboolean(vm, -1);
    lua_pop(vm, 1);
    return on;
  }
  bool readLayout() {
    if (lua_istable(vm, 2)) {
      layout.columns = field("columns", 9, maxColumns);
      layout.rows = field("rows", 9, maxRows);
      layout.box = field("box", layout.columns == 9 ? 3 : 0, maxColumns);
      layout.chess = flag("chess");
      layout.clues = flag("clues");
      layout.notes = flag("notes");
    } else if (!lua_isnil(vm, 2)) {
      return false;
    }
    lua_settop(vm, 1);
    return layout.columns > 0 && layout.rows > 0 && layout.box >= 0;
  }
  bool readClues(bool& changed) {
    if (!lua_istable(vm, 6)) return false;
    for (int i = 0; i < layout.columns + layout.rows; i++) {
      lua_rawgeti(vm, 6, i + 1);
      char before[sizeof(frame.clues[i])];
      memcpy(before, frame.clues[i], sizeof(before));
      if (!text(-1, frame.clues[i], sizeof(frame.clues[i]))) return false;
      changed |= strcmp(before, frame.clues[i]) != 0;
      lua_pop(vm, 1);
    }
    return true;
  }
  bool readNotes() {
    if (!lua_istable(vm, 6)) return false;
    for (int i = 0; i < layout.columns * layout.rows; i++) {
      lua_rawgeti(vm, 6, i + 1);
      const auto v = lua_tointeger(vm, -1);
      if (!lua_isinteger(vm, -1) || v < 0 || v > 511) return false;
      displayChanged |= frame.notes[i] != v;
      frame.notes[i] = static_cast<uint16_t>(v);
      lua_pop(vm, 1);
    }
    return true;
  }
  bool text(int index, char* dst, size_t capacity, bool mayBeEmpty = false) {
    if (lua_type(vm, index) != LUA_TSTRING) return false;
    size_t n = 0;
    const char* src = lua_tolstring(vm, index, &n);
    if ((!n && !mayBeEmpty) || n >= capacity) return false;
    for (size_t i = 0; i < n; i++)
      if (src[i] < 32 || src[i] > 126) return false;
    displayChanged |= strcmp(dst, src) != 0;
    memcpy(dst, src, n + 1);
    return true;
  }
  static void* allocate(void* context, void* ptr, size_t old, size_t n) {
    auto& self = *static_cast<PuzzleVM*>(context);
    const size_t base = self.used - (ptr ? old : 0);
    if (!n) {
      free(ptr);
      self.used = base;
      return nullptr;
    }
    if (n > budget - base) return nullptr;
    void* next = realloc(ptr, n);
    if (next) {
      self.used = base + n;
      if (self.high < self.used) self.high = self.used;
    }
    return next;
  }
  static void interrupt(lua_State* s, lua_Debug*) {
    // The caller only needs failure. Avoid formatting a traceback at the budget limit.
    lua_pushnil(s);
    lua_error(s);
  }
  bool call(int args, int results) {
    lua_sethook(vm, interrupt, LUA_MASKCOUNT, 100000);
    const int status = lua_pcall(vm, args, results, 0);
    lua_sethook(vm, nullptr, 0, 0);
    return status == LUA_OK;
  }
};
