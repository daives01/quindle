#pragma once
#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#include "util/FingerTracker.h"

enum class InputType { Text, Password, Url };

// Text entry on the FreeInkUI keyboard component: the SDK layout tables and
// keyboard() place and draw the keys, and this activity owns touch, the text
// field, cursor editing, and the URL snippet layouts.
class KeyboardEntryActivity : public Activity {
 public:
  explicit KeyboardEntryActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                 std::string title = "Enter Text", std::string initialText = "",
                                 const size_t maxLength = 0, InputType inputType = InputType::Text)
      : Activity("KeyboardEntry", renderer, mappedInput),
        title(std::move(title)),
        text(std::move(initialText)),
        maxLength(maxLength),
        inputType(inputType) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return true; }

 private:
  std::string title;
  // Typing goes on while a frame is drawn: loop() holds this, render() copies the text under it.
  std::mutex textMutex;
  std::string text;
  size_t maxLength;
  InputType inputType;
  bool passwordVisible = false;

  ButtonNavigator buttonNavigator;

  // Keyboard layers. The letter/symbol layers come from the SDK's builtin
  // layouts (with the always-visible number row); the URL layers are
  // app-defined tables in the .cpp.
  freeink::ui::KeyboardLayoutId layoutId = freeink::ui::KeyboardLayoutId::QwertyEn;
  // Asks the SDK for a layout variant with the language key. Only the Latin
  // layouts honour it; the Cyrillic, Hebrew and Arabic tables carry the key
  // either way.
  // Resolved once in onEnter(): the set cannot change while a keyboard is on
  // screen, and currentLayout() runs on every loop pass.
  bool showLangKey = false;
  bool shifted = false;
  bool symbols = false;
  bool urlPanel = false;  // URL snippet panel replaces the letter layer

  // The widest layout registers 48 keys. render() only draws from its table. loop() lays out its own
  // from the current layer, so a letter after Shift counts before the new layer is on screen.
  freeink::ui::InteractionBuffer<56> drawnKeys;
  freeink::ui::InteractionBuffer<56> touchKeys;
  const freeink::ui::KeyboardLayout* touchLayout = nullptr;  // the layer touchKeys holds

  // GPIO selection over the current layout grid (row/col in layout terms;
  // the bottom action row is just the last row).
  int selRow = 0;
  int selCol = 0;

  bool confirmHeld = false;
  bool confirmLongHandled = false;

  bool cursorMode = false;
  bool togglePos = false;
  size_t cursorPos = 0;  // byte offset into text (always on a code point boundary)
  bool upHeld = false;
  bool upLongHandled = false;
  bool downHeld = false;
  bool downLongHandled = false;
  bool rightHeld = false;
  bool rightLongHandled = false;
  size_t savedCursorPos = 0;
  size_t rightStartCursorPos = 0;

  FingerTracker fingers;
  int pressedKey = -1;  // drawn dark; index in the layer
  uint32_t pressedAt = 0;
  FingerTracker::Finger* lastTypedFinger = nullptr;  // its hold swaps the letter for lastTypedAlt
  size_t lastTypedLength = 0;
  std::string lastTypedAlt;
  bool typing = false;             // this touch began on a key: q then p can look like a swipe back
  std::atomic<bool> drawn{false};  // touches count once the keys are on their way to the screen

  std::atomic<bool> changed{false};      // render() has something new to draw
  std::atomic<bool> leaving{false};      // the next screen is waiting for render() to return
  std::atomic<bool> shortPasses{false};  // the panel takes typing refreshes, so a key can clear again
  const freeink::ui::KeyboardLayout* shownLayout = nullptr;  // render() only: what the framebuffer holds
  int shownKey = -1;
  bool shownOverKeys = false;

  int delPressCount = 0;
  bool hintVisible = false;
  unsigned long hintShowTime = 0;

  void repaint();
  // The whole screen, or only what differs from the framebuffer.
  void draw(bool whole);
  void onComplete(std::string text);
  void onCancel();
  bool cursorPositionFromPoint(int x, int y, size_t& position) const;
  std::string displayTextForCurrentState() const;
  // Advance of s[start, end) measured in place by temporarily null-terminating
  // at `end` — avoids a substr temporary per measurement.
  int measureRange(std::string& s, int start, int end) const;
  bool rangeIsRtl(std::string& s, int start, int end) const;
  // Largest line end in (start, s.length()] whose advance fits maxWidth.
  // Binary search over the monotonic prefix advance; always advances at least
  // one byte so an oversized glyph cannot stall the wrap loop.
  int lineBreakEnd(std::string& s, int start, int maxWidth) const;

  const freeink::ui::KeyboardLayout& currentLayout() const;
  const freeink::ui::KeyboardKey* selectedKey() const;
  int selectedLogicalIndex() const;
  void clampSelection();
  void moveSelectionRow(int delta);
  void moveSelectionCol(int delta);
  // Grid walk in reading order, for boards with no Left/Right keys.
  void moveSelectionLinear(int delta);
  bool syncSelectionToValue(int16_t value);
  // Handles one key activation (by stable key id). Returns true when the
  // screen needs a repaint; OK/cancel finish the activity instead.
  bool activateValue(int16_t value, bool longPress);
  bool clearAllOrAltOnSelected();

  void insertUtf8(const char* out);
  bool backspaceUtf8();
  static size_t utf8Prev(const std::string& s, size_t pos);
  static size_t utf8Next(const std::string& s, size_t pos);

  freeink::ui::Rect keyboardRect(const freeink::ui::KeyboardLayout& layout) const;
  int inputTop(const freeink::ui::KeyboardLayout& layout) const;
  int fieldLineOffset() const;  // from the top of a line of text to the rule under it
  freeink::ui::Rect keysRect(const freeink::ui::KeyboardLayout& layout) const;
  freeink::ui::KeyboardProps keyboardProps(const freeink::ui::KeyboardLayout& layout) const;
  int keyIndexAt(int x, int y);
  void pressKey(FingerTracker::Finger& finger);
  void holdKey(FingerTracker::Finger& finger);
  // True when the entry was submitted.
  bool handleTouch();

  static constexpr uint16_t LONG_PRESS_MS = 500;
  static constexpr uint16_t DEL_LONG_PRESS_MS = 1500;
  static constexpr uint16_t TOUCH_LONG_PRESS_MS = 350;
  static constexpr uint16_t TOUCH_DEL_LONG_PRESS_MS = 900;
  static constexpr uint32_t KEY_DARK_MS = 350;  // long enough that steady typing never clears a key on its own
  static constexpr int KEY_REACH_PX = 24;

  // App-specific key id: toggles the URL snippet panel (URL fields only).
  static constexpr int16_t URL_PANEL_KEY = -3;
};
