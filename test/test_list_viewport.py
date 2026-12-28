"""Run with python3 test/test_list_viewport.py (requires a host C++ compiler)."""

from pathlib import Path
from host_sources import emit_sources
import subprocess
import tempfile

def template(text, name):
    """The production template function, without its header's dependencies."""
    return "template <typename Screen>\nvoid " + name + text.split("void " + name, 1)[1].split("\n}\n", 1)[0] + "\n}\n"

ROOT = Path(__file__).resolve().parents[1]
# Compile the production method without the activity's hardware dependencies.
source = (ROOT / "src/activities/UiListActivity.cpp").read_text()
method = source.split("void UiListActivity::syncListViewport(", 1)[1]
method = "void UiListActivity::syncListViewport(" + method.split(
    "\nvoid UiListActivity::drawChrome", 1
)[0]
harness = r"""
#include <components/lists/list.h>
#include <cassert>
namespace fui = freeink::ui;
struct UiScreen {
  int16_t height = 80;
  fui::ThemeTokens look;
  const fui::ThemeTokens& theme() const { return look; }
  void syncListViewport(fui::ListNav& nav, fui::ListProps& props, int count, int offset) {
    nav.syncToProps({0, 0, 200, height}, 20, 0, count, props, offset);
  }
};
struct UiListActivity {
  fui::ListNav nav;
  int count = 16;
  bool hidden = false;
  bool cursorHidden() const { return hidden; }
  fui::ListNav& activeNav() { return nav; }
  int listCount() const { return count; }
  void syncListViewport(UiScreen&, fui::ListProps&, int = 0);
};
""" + template((ROOT / "src/components/UiAppHelpers.h").read_text(), "hideListCursor") + method + r"""
int main() {
  for (int offset : {0, 1}) for (bool hidden : {false, true}) {
    UiListActivity activity;
    activity.hidden = hidden;
    UiScreen screen;
    fui::ListProps props;
    auto& nav = activity.nav;
    nav.reset(offset);
    activity.syncListViewport(screen, props, offset);
    nav.onListRendered(0, 4, true);
    nav.requestScroll(4);
    activity.syncListViewport(screen, props, offset);
    assert(nav.top == 4 && props.topIndex == 4 && nav.selected == offset);
    nav.onListRendered(4, 4, false);
    nav.selected = 5 + offset;
    nav.requestScroll(-4);
    activity.syncListViewport(screen, props, offset);
    assert(nav.top == 0 && props.topIndex == 0 && nav.selected == 5 + offset);

    // Wrapped settings rows: button follow must preserve the measured viewport
    // even when the fixed-height estimate says the entire list fits.
    activity.count = 6;
    screen.height = 160;
    nav.onListRendered(2, 3, true);
    nav.drawnCount = 6;
    nav.requestSelection(3 + offset);
    activity.syncListViewport(screen, props, offset);
    assert(nav.top == 2 && props.topIndex == 2);
    // A hidden cursor changes how the row looks, not which row the list keeps in view.
    assert(props.selectedIndex == 3);
    assert(props.rowStyles.explicitlySet == hidden);
  }
}
"""
emit_sources({"test.cpp": "#include <initializer_list>\n" + harness})
with tempfile.TemporaryDirectory() as directory:
    cpp = Path(directory) / "viewport.cpp"
    executable = Path(directory) / "viewport"
    cpp.write_text("#include <initializer_list>\n" + harness)
    subprocess.run([
        "c++", "-std=c++17", "-I",
        str(ROOT / "freeink-sdk/libs/ui/FreeInkUI/include"),
        str(ROOT / "freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp"),
        str(cpp), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
print("List viewport regression checks passed")
