#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifdef PUZZLE_PROFILE
#include "profile.h"
#endif
#include "../src/activities/puzzles/PuzzleVM.h"
#ifdef PUZZLE_PROFILE
#undef lua_sethook
#endif

std::string read(const char* file) {
  std::ifstream in(file);
  assert(in);
  return std::string(std::istreambuf_iterator<char>(in), {});
}
struct Data {
  std::string text;
  size_t stride = 0;
};
// Same contract as PuzzleActivity::readRecord.
size_t loadRecord(void* context, int n, char* dst, size_t capacity) {
  const auto& data = *static_cast<Data*>(context);
  const size_t length = data.stride - 1, start = (n - 1) * data.stride;
  assert(length <= capacity);
  if (start + length > data.text.size()) return 0;
  data.text.copy(dst, length, start);
  return length;
}
// Splits an app into its code and its data records.
std::string split(const std::string& app, Data& data) {
  const auto marker = app.find("\n-- data\n");
  assert(marker != std::string::npos && marker <= PuzzleVM::maxSource);
  data.text = app.substr(marker + 9);
  data.stride = data.text.find('\n') + 1;
  assert(data.text.size() % data.stride == 0);
  return app.substr(0, marker);
}
int main(int argc, char** argv) {
  std::ofstream trace;
  if (argc == 2) {
    trace.open(argv[1], std::ios::binary);
    assert(trace);
  }
  Data data;
  const auto mines = read("apps/built/Minesweeper.lua");
  static_assert(sizeof(lua_Integer) == 4 && sizeof(lua_Number) == 4);
  PuzzleVM vm;
  vm.readRecord = loadRecord;
  vm.recordContext = &data;
  size_t peak = 0;
  auto& f = vm.frame;

  auto record = [&] {
    peak = std::max(peak, vm.peak());
#ifdef PUZZLE_PROFILE
    profile::peak = peak;
#endif
    if (trace.is_open()) {
      trace << f.message << '\0' << f.tools << '\0' << f.levels << '\0';
      trace.write(reinterpret_cast<const char*>(f.cells), sizeof(f.cells));
      trace.write(reinterpret_cast<const char*>(f.save), sizeof(f.save));
      assert(trace);
    }
  };
  auto run = [&](const std::string& code) {
    const bool ok = vm.start(code.data(), code.size());
    if (ok) record();
    return ok;
  };
  auto tap = [&](int i, int seconds = 0) {
    const auto old = f;
    assert(vm.step(i, seconds));
    const bool changed = strcmp(old.message, f.message) || strcmp(old.tools, f.tools) || strcmp(old.levels, f.levels) ||
                         memcmp(old.cells, f.cells, sizeof(f.cells)) || memcmp(old.notes, f.notes, sizeof(f.notes)) ||
                         memcmp(old.clues, f.clues, sizeof(f.clues));
    assert(changed == vm.displayChanged);
    assert((memcmp(old.save, f.save, sizeof(f.save)) != 0) == vm.saveChanged);
    record();
  };
  auto resume = [&](const std::string& code) {
    const auto old = f;
    assert(run(code));
    assert(!memcmp(old.save, f.save, sizeof(f.save)) && !memcmp(old.cells, f.cells, sizeof(f.cells)));
  };
  // A finished board ignores taps outside its one button.
  auto stays = [&] {
    for (const int key : {1, 40, 102}) {
      tap(key);
      assert(!vm.displayChanged && !vm.saveChanged);
    }
  };
  const auto recordAt = [&](int n) { return data.text.substr((n - 1) * data.stride, data.stride - 1); };
  const auto number = [&](int at) { return f.save[at] + 256 * f.save[at + 1]; };

  // The solved puzzles on row `level` of the menu, such as "12 of 500".
  const auto progress = [&](int level) {
    std::string row = f.levels;
    while (level--) row.erase(0, row.find('|') + 1);
    row.erase(std::min(row.find('|'), row.size()));
    return row.substr(row.find(':') + 1);
  };
  const auto of = [](int solved, int all) { return std::to_string(solved) + " of " + std::to_string(all); };

  const auto sudoku = split(read("apps/built/Sudoku.lua"), data);
  const int grids = data.text.size() / data.stride / 3;
  f = {};
  assert(run(sudoku));
  for (int level = 0; level < 3; level++) {
    const int base = 2 + 164 * level;
    tap(121 + level);
    std::string menu;
    for (int i = 0; i < 3; i++) {
      constexpr const char* NAMES[] = {"Easy", "Medium", "Hard"};
      menu += std::string(i ? "|" : "") + (i == level ? "*" : "") + NAMES[i] + ":" + of(i < level ? grids : 0, grids);
    }
    assert(f.levels == menu && !f.message[0]);
    for (int n = 1; n <= grids; n++) {
      const auto grid = recordAt(level * grids + n);
      assert(number(base) == n);
      for (int i = 0; i < 81; i++) assert(f.cells[i] == (grid[i] <= '9' ? grid[i] - '0' : ' '));
      for (int i = 0; i < 81; i++) {
        if (grid[i] <= '9') continue;
        assert(strcmp(f.tools, "*Next"));
        tap(i + 1);
        assert(f.cells[i] == -' ');
        tap(100 + grid[i] - 'a' + 1);
      }
      assert(!strcmp(f.message, "0:00") && !strcmp(f.tools, "*Next") && progress(level) == of(n, grids));
      stays();
      if (n % 50 == 0) resume(sudoku);
      tap(101);
    }
    assert(number(base) == 1);
  }
  // Notes, mistakes, erasing and a place on each level.
  f = {};
  assert(run(sudoku));
  {
    const auto grid = recordAt(1);
    int first = 0, second = 0, given = 0;
    for (int i = 81; i > 0; i--) {
      if (grid[i - 1] <= '9') given = i;
    }
    for (int i = 1; i <= 81; i++) {
      if (grid[i - 1] <= '9') continue;
      if (!first) {
        first = i;
      } else if ((i - 1) / 9 == (first - 1) / 9 && !second) {
        second = i;
      }
    }
    const int right = grid[first - 1] - 'a' + 1, wrong = right % 9 + 1;
    tap(given);
    tap(105);
    assert(!vm.saveChanged && !vm.displayChanged);
    tap(111);
    assert(strstr(f.tools, "*Notes"));
    tap(second);
    tap(100 + right);
    tap(100 + wrong);
    assert(f.notes[second - 1] == (1 << (right - 1) | 1 << (wrong - 1)) && f.cells[second - 1] == -' ');
    tap(111);
    tap(first);
    tap(100 + right);
    assert(f.cells[first - 1] == -('0' + right) && f.notes[second - 1] == 1 << (wrong - 1));
    tap(112);
    assert(!strcmp(f.message, "No mistakes"));
    tap(100 + wrong);
    tap(112);
    assert(!f.message[0] && f.cells[first - 1] == -'!');
    tap(first);
    assert(f.cells[first - 1] == '0' + wrong);
    tap(122);
    tap(113);
    assert(number(2) == 1 && number(166) == 2);
    resume(sudoku);
    tap(121);
    assert(f.cells[first - 1] == '0' + wrong && f.notes[second - 1] == 0);
    tap(first);
    tap(100 + wrong);
    assert(f.cells[first - 1] == -' ');
    // Leaving a started grid takes two taps in a row; the other direction or anything else starts over.
    tap(second);
    tap(100 + wrong);
    for (int other : {110, 112, second}) {
      tap(113);
      assert(!strcmp(f.message, "Clear this board?") && strstr(f.tools, "|*>") && number(2) == 1);
      tap(other);
      if (other == 110) tap(112);
      assert(!strstr(f.tools, "*>") && !strstr(f.tools, "*<") && number(2) == 1);
    }
    tap(113);
    tap(113);
    assert(number(2) == 2 && f.save[2 + 2 * second] == 0);
    tap(110);
    assert(number(2) == 1);
    tap(110);
    assert(number(2) == grids);
    tap(113);
    assert(number(2) == 1);
    // Times: kept per level, stopped once solved, and compared with the best.
    const auto solve = [&](int seconds) {
      const auto now = recordAt(number(2));
      int left = 0;
      for (char d : now) left += d > '9';
      for (int i = 0; i < 81; i++) {
        if (now[i] <= '9') continue;
        tap(i + 1);
        tap(100 + now[i] - 'a' + 1, --left ? 0 : seconds);
      }
    };
    tap(first, 30);
    tap(first, 30);
    tap(122, 999);
    tap(121, 999);
    tap(120, 5);
    resume(sudoku);
    solve(10);
    assert(!strcmp(f.message, "1:15"));
    tap(120, 500);
    assert(!strcmp(f.message, "1:15"));
    resume(sudoku);
    tap(101);
    solve(3725);
    assert(!strcmp(f.message, "1:02:05   Best 1:15"));
    tap(101);
    for (int i = 0; i < 300; i++) tap(120, 300);
    solve(0);
    assert(!strcmp(f.message, "18:12:15   Best 1:15"));
    tap(101);
    solve(9);
    assert(!strcmp(f.message, "0:09") && progress(0) == of(4, grids));
    // A puzzle solved again counts once.
    tap(101);
    tap(110);
    solve(1);
    assert(progress(0) == of(4, grids));
  }
  std::cout << 3 * grids << " Sudoku grids, notes, mistakes and levels passed, peak " << peak << "\n";
#ifdef PUZZLE_PROFILE
  profile::report("Sudoku");
#endif

  peak = 0;
  constexpr int MINES[] = {10, 14, 18};
  for (int level = 0; level < 3; level++) {
    const auto* s = f.save + 1 + 85 * level;
    const std::string left = std::to_string(MINES[level] - 1) + " mines";
    for (int first = 1; first <= 81; first++) {
      f = {};
      assert(run(mines));
      tap(121 + level);
      tap(first);
      assert(f.cells[first - 1] == ' ');
      int count = 0, mine = 0;
      for (int i = 0; i < 81; i++) {
        if (s[i] >= 4) {
          count++;
          mine = i + 1;
        }
      }
      assert(count == MINES[level]);
      tap(102);
      tap(mine);
      assert(f.cells[mine - 1] == -'F' && f.message == left);
      resume(mines);
      // Another level has its own board.
      tap(121 + (level + 1) % 3);
      assert(f.cells[first - 1] == -' ');
      tap(121 + level);
      assert(f.cells[mine - 1] == -'F' && f.cells[first - 1] == ' ');
      tap(mine);
      tap(101);
      tap(mine);
      assert(!f.message[0] && !strcmp(f.tools, "*New game"));
      stays();
      tap(101);
      tap(first, 500);  // the clock starts with the first square
      tap(120, 61);
      for (int i = 0; i < 81 && !s[84]; i++) {
        if (s[i] == 0) tap(i + 1);
      }
      assert(!strcmp(f.message, "1:01"));
      resume(mines);
    }
  }
  std::cout << "243 Minesweeper openings, flags, losses, wins and levels passed, peak " << peak << "\n";
#ifdef PUZZLE_PROFILE
  profile::report("Minesweeper");
#endif

  peak = 0;
  const auto chess = split(read("apps/built/Chess.lua"), data);
  const int categories = 9, puzzles = data.text.size() / data.stride / categories;
  const auto shown = [&](int square) { return static_cast<char>(abs(f.cells[square - 1])); };
  f = {};
  assert(run(chess));
  assert(vm.layout.columns == 8 && vm.layout.rows == 8 && vm.layout.chess);
  for (int level = 0; level < categories; level++) {
    const int base = 1 + 3 * level;
    tap(121 + level);
    for (int n = 1; n <= puzzles; n++) {
      const auto puzzle = recordAt(level * puzzles + n);
      const int steps = puzzle[65] - '0';
      const auto square = [&](int i) { return puzzle[66 + i] - 39; };
      assert((level < 3 ? steps == level + 1 : steps >= 1 && steps <= 3) && number(base) == n);
      const char* side = puzzle[64] == 'w' ? "White to play" : "Black to play";
      assert(!strcmp(f.message, side));
      for (int i = 0; i < 64; i++) assert(shown(i + 1) == (puzzle[i] == '.' ? ' ' : puzzle[i]));
      if (n % 5 == 0) {
        tap(102);
        assert(f.cells[square(0) - 1] < 0 && !strcmp(f.message, side));
        tap(102);
        assert(f.cells[square(1) - 1] < 0 && !strcmp(f.message, side));
      }
      for (int step = 0; step < steps; step++) {
        const int from = square(4 * step), to = square(4 * step + 1);
        const char piece = shown(from);
        // Every wrong target leaves the board alone.
        if (n % 25 == 0) {
          for (int z = 1; z <= 64; z++) {
            const bool own = shown(z) != ' ' && (shown(z) > 'Z') == (puzzle[64] == 'b');
            if (z == to || own) continue;
            if (f.cells[from - 1] >= 0) tap(from);
            tap(z);
            assert(shown(from) == piece && !strcmp(f.message, "Not that move"));
          }
        }
        tap(from);
        if (f.cells[from - 1] >= 0) tap(from);
        tap(to);
        const bool promoted = (piece | 32) == 'p' && to <= 8;
        if (step + 1 == steps) {
          assert(!f.message[0] && shown(to) == (promoted ? piece + 1 : piece));
        } else {
          assert(!strcmp(f.message, side) && shown(square(4 * step + 3)) != ' ');
          if (n % 10 == 0) {
            // The place on this level survives a look at another one.
            const auto before = f;
            tap(121 + (level + 1) % categories);
            tap(121 + level);
            assert(!memcmp(before.cells, f.cells, sizeof(f.cells)) && !memcmp(before.save + base, f.save + base, 3));
          }
        }
        if (n % 5 == 0) resume(chess);
      }
      assert(!strcmp(f.tools, "*Next") && progress(level) == of(n, puzzles));
      stays();
      tap(101);
    }
    assert(number(base) == 1);
    tap(101);
    assert(number(base) == puzzles);
    tap(103);
    tap(103);
    assert(number(base) == 2);
  }
  memset(f.save, 255, sizeof(f.save));
  assert(run(chess));
  assert(f.save[0] == 0 && number(1) == 1 && f.save[3] == 0 && progress(8) == of(puzzles, puzzles));
  std::cout << categories * puzzles << " chess puzzles, hints, wrong moves and levels passed, peak " << peak << "\n";
#ifdef PUZZLE_PROFILE
  profile::report("Chess");
#endif

  peak = 0;
  const auto nonograms = split(read("apps/built/Nonograms.lua"), data);
  const int patterns = 300, pictures = data.text.size() / data.stride - 3 * patterns;
  f = {};
  assert(run(nonograms));
  assert(vm.layout.columns == 10 && vm.layout.rows == 10 && vm.layout.clues);
  for (int level = 0; level < 4; level++) {
    const int base = 2 + 27 * level;
    tap(121 + level);
    for (int n = 1; n <= (level ? patterns : pictures); n++) {
      const auto hex = recordAt((level ? pictures + (level - 1) * patterns : 0) + n);
      std::string picture;
      for (int i = 0; i < 25; i++) {
        const int v = std::stoi(hex.substr(i, 1), nullptr, 16);
        for (int bit = 8; bit; bit /= 2) picture += v & bit ? '#' : '.';
      }
      assert(number(base) == n);
      for (int line = 0; line < 20; line++) {
        std::string clue;
        for (int i = 0, runLength = 0; i <= 10; i++) {
          if (i < 10 && picture[line < 10 ? i * 10 + line : (line - 10) * 10 + i] == '#') {
            runLength++;
          } else if (runLength) {
            clue += (clue.empty() ? "" : " ") + std::to_string(runLength);
            runLength = 0;
          }
        }
        assert(f.clues[line] == (clue.empty() ? "0" : clue));
      }
      tap(120, n % 10);
      const int blank = picture.find('.') + 1, filled = picture.find('#') + 1;
      tap(101);
      tap(blank);
      tap(104);
      assert(!f.message[0] && f.cells[blank - 1] == -'!');
      tap(blank);
      assert(f.cells[blank - 1] == ' ');
      tap(102);
      tap(blank);
      tap(filled);
      assert(f.cells[blank - 1] == 'x' && strstr(f.tools, "*Mark"));
      tap(121 + (level + 1) % 4);
      tap(121 + level);
      if (n % 10 == 0) resume(nonograms);
      assert(f.cells[blank - 1] == 'x' && f.cells[filled - 1] == 'x');
      tap(101);
      for (int i = 0; i < 100; i++) {
        if (picture[i] != '#') continue;
        assert(strcmp(f.tools, "*Next"));
        tap(i + 1);
      }
      std::string name = hex.substr(25, 12);
      name.erase(name.find_last_not_of(' ') + 1);
      assert(f.message == name + (name.empty() ? "" : "   ") + "0:0" + std::to_string(n % 10) &&
             f.cells[blank - 1] == ' ');
      assert(!strcmp(f.tools, "*Next") && progress(level) == of(n, level ? patterns : pictures));
      stays();
      tap(101);
    }
    assert(number(base) == 1);
    tap(103);
    assert(number(base) == (level ? patterns : pictures));
    tap(1);
    tap(105);
    assert(strstr(f.tools, "|*>") && !strcmp(f.message, "Clear this board?"));
    tap(105);
    assert(number(base) == 1);
  }
  std::cout << pictures + 3 * patterns << " nonograms, clues, marks, mistakes and levels passed, peak " << peak << "\n";
#ifdef PUZZLE_PROFILE
  profile::report("Nonograms");
#endif
  // Bad layouts are refused. Reading outside the records gives nothing.
  const std::string handler = "return function(k,s,d) return d(9999) or 'ok','T',{},{} end,";
  for (const auto layout :
       {"5", "{columns=11}", "{rows=0}", "{box=-1}", "{columns='x'}", "{clues=true}", "{notes=true}"}) {
    assert(!run(handler + layout));
  }
  assert(
      run("local b,s={},{} for i=1,512 do b[i]=32 s[i]=0 end return function(k,_,d) "
          "return (d(9999) or d(0) or d(1,999) or d(1,0)) and 'data' or 'none','T',b,s end"));
  assert(!strcmp(f.message, "none"));
  vm.readRecord = nullptr;
  if (trace.is_open()) trace.close();
  f = {};
  f.save[82] = 13;
  f.save[11] = 1;  // An unplanted board cannot have an open cell.
  assert(run(mines));
  assert(f.save[11] == 0 && f.save[82] == 1);
  std::cout << "PASS unplanted board with an open cell resets before rendering\n";

  // A gesture can change the display, the save, both, or neither.
  const std::string partial_changes = R"(
    local board, save = {}, {}
    for i=1,81 do board[i]=32 end
    for i=1,512 do save[i]=0 end
    return function(k)
      if k==1 then save[1]=7 end
      if k==2 then board[81]=33 end
      if k==3 then save[1]=9; save[96]=256 end
      return "Test","T",board,save
    end
  )";
  assert(run(partial_changes));
  tap(1);
  assert(!vm.displayChanged && vm.saveChanged);
  tap(2);
  assert(vm.displayChanged && !vm.saveChanged);
  const auto previous = f;
  assert(!vm.step(3));
  assert(!vm.bytes() && !memcmp(previous.save, f.save, sizeof(f.save)));
  assert(run(partial_changes + std::string(PuzzleVM::maxSource - partial_changes.size(), ' ')));
  std::cout << "PASS independent display and save changes, late invalid frame\n";

  for (const auto bad :
       {"", "not lua", "\x1bLua", "return 9", "return function() while true do end end", "while true do end",
        "local a='x' while true do a=a..a end", "return os.time()", "return io.open('x')", "return debug.sethook()",
        "local function f() return 1+f() end return f()", "return function() return 'a','x',{999},{} end"}) {
    assert(!run(bad));
    assert(!vm.bytes());
  }
  assert(!run(std::string(8193, ' ')));
  for (int i = 0; i < 100; i++) {
    f = {};
    assert(run(mines));
    tap(1);
    vm.stop();
    assert(!vm.bytes());
  }
  std::cout << "PASS invalid sources, bad frames, memory, instruction limits and 100 reloads\n";
}
