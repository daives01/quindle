#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "activities/CatalogActivity.h"
#include "libby/Platform.h"
#include "util/BackgroundTask.h"

class CrossPointWebServer;
namespace libby {
struct Device;
class Shelf;
}  // namespace libby

// Books borrowed in Libby: the list, downloads, and what to do when Libby or
// the book account is not set up yet. Network work runs in the background.
class LibbyActivity final : public CatalogActivity {
 public:
  LibbyActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  ~LibbyActivity() override;

  void onEnter() override;
  void onExit() override;
  void loop() override;

 protected:
  int listCount() const override { return static_cast<int>(rows.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  bool handleCustomInput() override;
  bool preventAutoSleep() override;
  void drawFooter() override;

  void startBrowse() override;
  bool hasSearch() const override { return false; }
  void performSearch(const std::string&) override {}
  void downloadFinished(bool) override {}
  void wifiSelectionCancelled() override;

 private:
  static constexpr freeink::ui::ActionId ACTION_REFRESH = ACTION_USER + 2;
  static constexpr freeink::ui::ActionId ACTION_SIGN_IN = ACTION_USER + 3;
  static constexpr freeink::ui::ActionId ACTION_TRANSFER = ACTION_USER + 4;

  // What needs the network. Kept so that Retry repeats it.
  enum class Task { Refresh, Link, Setup, SignIn, Download, Upload };
  // CatalogActivity's names for the code and web page screens.
  static constexpr State LINKING = State::AUTH;
  static constexpr State SETUP = State::NO_TOKEN;

  struct Row {
    std::string title;
    std::string author;
    std::string due;   // or the wait for a hold
    std::string path;  // empty unless the book is on the reader
    bool hold = false;
  };

  void begin(Task next);
  void startWork(std::function<libby::Status()> work);
  void workFinished();
  libby::Status refresh();
  libby::Status link();
  void startSetup();
  void setupLoop();
  void closeServer();
  void transferAnotherWay();
  void accountAdded();
  void enterAccount();
  void askUser();
  void askPassword();
  void ask(std::unique_ptr<Activity> screen, std::function<void(const ActivityResult&)> next);
  void wipePassword();
  void showList();
  void failWith(const libby::Status& status);
  void pollDownload();
  std::string activeCode() const;
  bool needsAccount() const;

  std::unique_ptr<libby::Device> device;
  std::unique_ptr<libby::Shelf> shelf;
  std::unique_ptr<CrossPointWebServer> server;

  Task task = Task::Refresh;
  int downloadIndex = -1;
  bool listLoaded = false;  // a list exists, even an empty one
  bool accountReady = false;
  bool clockReady = false;
  bool setupOffered = false;  // shown once by itself, then only for a download
  bool homeAfterCancel = false;
  bool refreshArmed = false;
  unsigned long setupDoneAt = 0;
  uint32_t shownCode = 0;

  std::vector<Row> rows;
  std::vector<freeink::ui::ListItem> items;
  std::string address;
  std::string uploadHint;
  std::string acsmPath;  // the file from the page, for the next download
  std::string user;
  std::string password;  // empty except on the way to a sign-in
  freeink::ui::Rect qrRect{};

  // The worker writes, loop() reads once it has finished.
  libby::Status workStatus;
  // The current Libby code. The worker fills the unused slot, then counts up.
  char codes[2][16] = {};
  std::atomic<uint32_t> codeCount{0};
  std::atomic<bool> claiming{false};

  BackgroundTask worker;  // last: it stops before anything it uses goes away
};
