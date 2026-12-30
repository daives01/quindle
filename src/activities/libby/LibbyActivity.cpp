#include "LibbyActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <FreeInkUIIcon.h>
#include <HalMemory.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <cinttypes>
#include <ctime>

#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/CatalogScreens.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"
#include "libby/Codec.h"
#include "libby/Device.h"
#include "libby/Shelf.h"
#include "network/CrossPointWebServer.h"
#include "util/BooksFolder.h"
#include "util/QrUtils.h"
#include "util/TaskWatchdog.h"

namespace fui = freeink::ui;
using libby::Error;
using libby::Status;

namespace {
constexpr char LOG_PATH[] = "/.crosspoint/libby-log.txt";
constexpr int CODE_ROUNDS = 5;
constexpr int POLLS_PER_CODE = 30;
constexpr int POLL_INTERVAL_MS = 2000;
// Time for the setup page to collect its last answer.
constexpr unsigned long SETUP_LINGER_MS = 4000;
constexpr unsigned long UPLOAD_LINGER_MS = 1000;
constexpr int16_t QR_SIZE = 198;
constexpr size_t MAX_CREDENTIAL = 255;

void logHeap(const char* when) {
  const auto heap = HalMemory::getInternalHeap();
  LOG_INF("LIBBY", "Internal RAM %s: %zu free, %zu largest", when, heap.freeBytes, heap.largestBlockBytes);
}

std::string dayOf(const int64_t epoch) {
  if (epoch <= 0) return {};
  const time_t at = static_cast<time_t>(epoch);
  struct tm local{};
  localtime_r(&at, &local);
  char day[16];
  strftime(day, sizeof(day), "%Y-%m-%d", &local);
  return day;
}
}  // namespace

LibbyActivity::LibbyActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : CatalogActivity("Libby", renderer, mappedInput) {}

LibbyActivity::~LibbyActivity() = default;

void LibbyActivity::onEnter() {
  CatalogActivity::onEnter();
  app.on(
      ACTION_REFRESH,
      [](const fui::ActionEvent&, void* user) {
        auto* self = static_cast<LibbyActivity*>(user);
        if (self->state != State::BROWSING) return;
        self->app.clearTapFlash();
        self->begin(Task::Refresh);
      },
      this);
  app.on(
      ACTION_SIGN_IN,
      [](const fui::ActionEvent&, void* user) {
        auto* self = static_cast<LibbyActivity*>(user);
        self->app.clearTapFlash();
        self->enterAccount();
      },
      this);
  app.on(
      ACTION_TRANSFER,
      [](const fui::ActionEvent&, void* user) { static_cast<LibbyActivity*>(user)->transferAnotherWay(); }, this);

  device = makeUniqueNoThrow<libby::Device>([this] { return worker.cancelled(); });
  if (device) shelf = makeUniqueNoThrow<libby::Shelf>(device->platform, booksfolder::forNewBooks());
  if (!shelf) {
    fail(StrId::STR_MEMORY_ERROR);
    return;
  }
  accountReady = device->store.load() == libby::AccountState::Ready;
  const bool linked = device->libby.load().ok();
  listLoaded = linked && shelf->load();
  if (listLoaded) {
    showList();
  } else {
    begin(linked ? Task::Refresh : Task::Link);
  }
}

// Unlike other catalogs this one opens books, so it turns Wi-Fi off in place
// instead of restarting the reader.
void LibbyActivity::onExit() {
  Activity::onExit();
  worker.stop();
  closeServer();
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    WiFi.mode(WIFI_OFF);
  }
}

bool LibbyActivity::needsAccount() const {
  if (accountReady) return false;
  for (const libby::Loan& loan : shelf->loans()) {
    if (!loan.isOpenFormat()) return true;
  }
  return false;
}

void LibbyActivity::begin(const Task next) {
  task = next;
  {
    RenderLock lock;
    statusMessage = tr(STR_LOADING);
  }
  checkAndConnectWifi();
}

void LibbyActivity::wifiSelectionCancelled() {
  if (listLoaded) {
    showList();
  } else {
    finish();
  }
}

// Wi-Fi is up: do what was asked.
void LibbyActivity::startBrowse() {
  if (!shelf) return fail(StrId::STR_MEMORY_ERROR);
  switch (task) {
    case Task::Refresh:
      beginLoading();
      startWork([this] { return refresh(); });
      break;
    case Task::Link:
      shownCode = codeCount = 0;
      claiming = false;
      beginLoading();
      startWork([this] { return link(); });
      break;
    case Task::Setup:
    case Task::Upload:
      startSetup();
      break;
    case Task::SignIn:
      beginLoading();
      startWork([this] {
        const Status status =
            device->adept.activate(device->store, libby::activationDeviceId(), user, password, password.empty());
        wipePassword();
        return status;
      });
      break;
    case Task::Download:
      if (downloadIndex < 0 || downloadIndex >= listCount()) return showList();
      homeAfterCancel = false;
      device->http.received = device->http.total = 0;
      beginDownload(rows[downloadIndex].title);
      startWork([this] {
        libby::Account* account = accountReady ? &device->store.account() : nullptr;
        const Status status = account && !acsmPath.empty()
                                  ? shelf->add(acsmPath, device->adept, *account)
                                  : shelf->download(downloadIndex, device->libby, device->adept, account);
        if (status.ok() && accountReady && !shelf->loans()[downloadIndex].isOpenFormat() && !device->store.saveCaches())
          LOG_ERR("LIBBY", "Could not save fulfillment cache");
        return status;
      });
      break;
  }
}

void LibbyActivity::startWork(std::function<Status()> work) {
  if (auto* fonts = renderer.getFontCacheManager()) {
    RenderLock lock(*this);
    fonts->releaseSdFontCaches();
  }
  const bool started = worker.start([this, work = std::move(work)] {
    if (!clockReady) {
      workStatus = device->prepareClock();
      if (!workStatus.ok()) return;
      clockReady = true;
    }
    workStatus = work();
    device->http.close();
  });
  if (!started) fail(StrId::STR_MEMORY_ERROR);
}

Status LibbyActivity::refresh() {
  std::vector<libby::Loan> loans;
  if (const Status status = device->libby.sync(loans); !status.ok()) return status;
  if (!shelf->update(std::move(loans), device->libby.holds(), device->libby.coverage())) return Error::Card;
  shelf->adopt(accountReady ? &device->store.account() : nullptr, device->adept);
  return {};
}

// A code lapses after about a minute, so a new one replaces it a few times.
Status LibbyActivity::link() {
  for (int round = 0; round < CODE_ROUNDS; round++) {
    std::string code;
    if (const Status status = device->libby.startLink(code); !status.ok()) return status;
    const uint32_t count = codeCount;
    snprintf(codes[(count + 1) % 2], sizeof(codes[0]), "%s", code.c_str());
    codeCount = count + 1;
    for (int poll = 0; poll < POLLS_PER_CODE; poll++) {
      for (int waited = 0; waited < POLL_INTERVAL_MS; waited += 100) {
        if (worker.cancelled()) return Error::Cancelled;
        delay(100);
      }
      bool entered = false;
      const Status status = device->libby.pollLink(code, entered);
      // A dropped poll loses nothing; a lapsed code gets replaced.
      if (status.error == Error::Server || status.error == Error::NotLinked) break;
      if (!status.ok() && status.error != Error::Network) return status;
      if (!entered) continue;
      claiming = true;
      std::vector<libby::Loan> loans;
      if (const Status linked = device->libby.finishLink(loans); !linked.ok()) return linked;
      if (!shelf->update(std::move(loans), device->libby.holds(), device->libby.coverage())) return Error::Card;
      shelf->adopt(accountReady ? &device->store.account() : nullptr, device->adept);
      return {};
    }
  }
  return Error::CodeLapsed;
}

void LibbyActivity::workFinished() {
  if (task == Task::SignIn) {
    wipePassword();      // the work may have stopped before using it
    task = Task::Setup;  // what Retry goes back to
    accountReady = device->store.load() == libby::AccountState::Ready;
    if (accountReady && workStatus.ok() && !homeAfterCancel) return accountAdded();
  }
  if (task == Task::Download && !workStatus.ok()) {
    LOG_ERR("LIBBY", "Download: %d %s", static_cast<int>(workStatus.error), workStatus.code.c_str());
    device->files.write(LOG_PATH, getLastLogs());
  }
  if (homeAfterCancel) return onGoHome();
  if (workStatus.error == Error::Cancelled) return listLoaded ? showList() : finish();
  if (!workStatus.ok()) {
    // Libby may refuse downloads outside its own apps. Its website still gives the file.
    if (task == Task::Download && workStatus.error == Error::Server && !shelf->loans()[downloadIndex].isOpenFormat()) {
      char hint[256];
      snprintf(hint, sizeof(hint), tr(STR_LIBBY_UPLOAD_HINT), workStatus.code.c_str());
      uploadHint = hint;
      acsmPath.clear();
      return begin(Task::Upload);
    }
    if (workStatus.error == Error::NotLinked && (task == Task::Refresh || task == Task::Download)) {
      return begin(Task::Link);
    }
    return failWith(workStatus);
  }
  if (task == Task::Download) library::markLibraryIndexDirty();
  listLoaded = true;
  if (task != Task::Download && !setupOffered && needsAccount()) {
    setupOffered = true;
    downloadIndex = -1;
    return begin(Task::Setup);
  }
  showList();
}

void LibbyActivity::showList() {
  {
    RenderLock lock(*this);
    closeRouting();
    rows.clear();
    items.clear();
    for (const libby::Loan& loan : shelf->loans()) {
      rows.push_back({loan.title, loan.author, dayOf(loan.due), shelf->onReader(loan) ? loan.path : std::string()});
    }
    // Holds follow the loans. Borrowing one is done in Libby.
    const size_t firstHold = rows.size();
    for (const libby::Hold& hold : shelf->holds()) {
      char wait[32] = "";
      if (hold.ready) {
        snprintf(wait, sizeof(wait), "%s", tr(STR_LIBBY_HOLD_READY));
      } else if (hold.waitDays >= 0) {
        snprintf(wait, sizeof(wait), hold.waitDays == 1 ? tr(STR_LIBBY_HOLD_DAY) : tr(STR_LIBBY_HOLD_DAYS),
                 hold.waitDays);
      }
      rows.push_back({hold.title, hold.author, wait, {}, true});
    }
    const fui::BitmapRef ON_READER = fui::bitmapFromIcon(icon_book_open_24);
    const fui::BitmapRef TO_DOWNLOAD = fui::bitmapFromIcon(icon_download_24);
    for (const Row& row : rows) {
      fui::ListItem item;
      item.label = row.title.c_str();
      item.subtitle = row.author.empty() ? nullptr : row.author.c_str();
      item.value = row.due.empty() ? nullptr : row.due.c_str();
      if (!row.hold) item.icon = row.path.empty() ? TO_DOWNLOAD : ON_READER;
      if (items.size() == firstHold) item.sectionHeading = tr(STR_LIBBY_HOLDS);
      item.actionValue = static_cast<int16_t>(items.size());
      items.push_back(item);
    }
    state = State::BROWSING;
  }
  requestUpdate();
}

void LibbyActivity::activateIndex(const int index) {
  if (state != State::BROWSING || index < 0 || index >= listCount() || rows[index].hold) return;
  app.clearTapFlash();
  if (!rows[index].path.empty()) return onSelectBook(rows[index].path);
  downloadIndex = index;
  acsmPath.clear();
  const bool blocked = !accountReady && !shelf->loans()[index].isOpenFormat();
  begin(blocked ? Task::Setup : Task::Download);
}

void LibbyActivity::failWith(const Status& status) {
  StrId message = StrId::STR_LIBBY_SERVICE_ERROR;
  switch (status.error) {
    case Error::Network:
      message = StrId::STR_CONNECTION_FAILED;
      break;
    case Error::Clock:
      message = StrId::STR_LIBBY_NO_CLOCK;
      break;
    case Error::Card:
    case Error::Unwritten:
      message = StrId::STR_CARD_WRITE_ERROR;
      break;
    case Error::CodeLapsed:
      message = StrId::STR_LIBBY_CODE_LAPSED;
      break;
    case Error::Outdated:
      message = StrId::STR_LIBBY_OUTDATED;
      break;
    case Error::Expired:
      message = StrId::STR_LIBBY_LOAN_ENDED;
      break;
    case Error::WrongAccount:
      message = StrId::STR_LIBBY_WRONG_ACCOUNT;
      break;
    case Error::Pending:
    case Error::PendingOther:
      message = StrId::STR_LIBBY_SIGN_IN_PENDING;
      break;
    case Error::Damaged:
      message = StrId::STR_LIBBY_ACCOUNT_DAMAGED;
      break;
    default:
      if (status.code == "E_AUTH_FAILED" || status.code == "E_AUTH_BAD_DEVICE_KEY_OR_PKCS12") {
        return fail(StrId::STR_LIBBY_WRONG_PASSWORD);
      }
      if (status.code == "E_ACT_TOO_MANY_ACTIVATIONS") return fail(StrId::STR_LIBBY_NO_ACTIVATIONS);
      break;
  }
  LOG_ERR("LIBBY", "Error %d %s", static_cast<int>(status.error), status.code.c_str());
  fail(message, status.code);
}

// A password or a file comes from a phone or computer.
void LibbyActivity::startSetup() {
  setupDoneAt = 0;
  delay(50);  // the idle task frees the stack of the work that led here
  logHeap("before the page");
  server = makeUniqueNoThrow<CrossPointWebServer>();
  if (server) server->begin(renderer, /*pagesOnly=*/true);
  logHeap("with the page");
  if (!server || !server->isRunning()) {
    server.reset();
    return fail(StrId::STR_CONNECTION_FAILED);
  }
  address = std::string("http://") + WiFi.localIP().toString().c_str() + "/libby";
  state = SETUP;
  requestUpdate();
}

void LibbyActivity::setupLoop() {
  for (int i = 0; i < 64 && server; i++) {
    resetTaskWatchdogIfSubscribed();
    server->handleClient();
  }
  const bool upload = task == Task::Upload;
  if (upload ? server->libbyFile().empty() : !server->libbyReady()) {
    setupDoneAt = 0;
    return;
  }
  if (setupDoneAt == 0) setupDoneAt = millis();
  if (millis() - setupDoneAt < (upload ? UPLOAD_LINGER_MS : SETUP_LINGER_MS)) return;
  // The page closes first: it and a download do not fit in internal RAM together.
  if (upload) acsmPath = server->libbyFile();
  closeServer();
  if (upload) return begin(Task::Download);
  accountReady = device->store.load() == libby::AccountState::Ready;
  accountAdded();
}

void LibbyActivity::closeServer() { server.reset(); }

// A cable or hotspot can bring the file too: a download looks for it on the card.
void LibbyActivity::transferAnotherWay() {
  if (state != SETUP || task != Task::Upload) return;
  closeServer();
  activityManager.goToFileTransfer();
}

void LibbyActivity::accountAdded() {
  if (accountReady && downloadIndex >= 0) return begin(Task::Download);
  showList();
}

void LibbyActivity::wipePassword() {
  libby::wipe(password.data(), password.size());
  password.clear();
}

// The same sign-in without a phone. The page closes first: only one of the two
// may use an activation.
void LibbyActivity::enterAccount() {
  if (state != SETUP || task != Task::Setup || !server || server->libbyBusy() || setupDoneAt != 0) return;
  closeServer();
  const libby::AccountState saved = device->store.load();
  if (saved == libby::AccountState::Damaged) return fail(StrId::STR_LIBBY_ACCOUNT_DAMAGED);
  const libby::Checkpoint* checkpoint = device->store.checkpoint();
  if (user.empty() && checkpoint) user = checkpoint->account;
  if (saved != libby::AccountState::Pending || !checkpoint) return askUser();

  // Sending it again needs no password, but may use another activation.
  user = checkpoint->account;
  ask(makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, user, tr(STR_LIBBY_RETRY_ACTIVATION), "",
                                              tr(STR_RETRY)),
      [this](const ActivityResult&) { begin(Task::SignIn); });
}

void LibbyActivity::askUser() {
  ask(makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_BYTEBOOKS_ID), user, MAX_CREDENTIAL),
      [this](const ActivityResult& result) {
        const std::string& text = std::get<KeyboardResult>(result.data).text;
        const size_t first = text.find_first_not_of(' ');
        user = first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(' ') - first + 1);
        if (user.empty()) return begin(Task::Setup);
        askPassword();
      });
}

void LibbyActivity::askPassword() {
  ask(makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_PASSWORD), "", MAX_CREDENTIAL,
                                               InputType::Password),
      [this](const ActivityResult& result) {
        password = std::get<KeyboardResult>(result.data).text;
        begin(password.empty() ? Task::Setup : Task::SignIn);
      });
}

// Opens a screen of the sign-in. Leaving it goes back to the QR code.
void LibbyActivity::ask(std::unique_ptr<Activity> screen, std::function<void(const ActivityResult&)> next) {
  if (!screen) return fail(StrId::STR_MEMORY_ERROR);
  {
    RenderLock lock;
    state = State::SEARCH_INPUT;
    statusMessage.clear();
  }
  startActivityForResult(std::move(screen), [this, next = std::move(next)](const ActivityResult& result) {
    if (result.isCancelled) return begin(Task::Setup);
    next(result);
  });
}

std::string LibbyActivity::activeCode() const {
  const uint32_t count = codeCount;
  if (count == 0) return {};
  std::string code = codes[count % 2];
  if (code.size() == 8) code.insert(4, " ");
  return code;
}

void LibbyActivity::pollDownload() {
  const size_t received = device->http.received;
  const size_t total = device->http.total;
  if (received == 0 || !shouldRenderProgress(received, total)) return;
  RenderLock lock;
  downloadProgress = received;
  downloadTotal = total;
  requestUpdate();
}

void LibbyActivity::loop() {
  if (state == State::LOADING || state == State::DOWNLOADING || state == LINKING) {
    if (!worker.running()) return workFinished();
    if (task == Task::Link && state != State::DOWNLOADING) {
      if (claiming && state == LINKING) {
        beginLoading();
      } else if (!claiming && shownCode != codeCount) {
        shownCode = codeCount;
        state = LINKING;
        requestUpdate();
      }
    }
    if (state == State::DOWNLOADING) pollDownload();
  }
  if (state == SETUP && server) setupLoop();
  if (state == SETUP && !server) return;
  CatalogActivity::loop();
}

bool LibbyActivity::handleCustomInput() {
  if (state == State::DOWNLOADING || state == State::LOADING || state == LINKING) {
    // Cancelling ends in workFinished(), once the card is clean again.
    routeTouch(mappedInput);
    if (mappedInput.wasHomeGesture()) homeAfterCancel = true;
    if (cancelDownload || homeAfterCancel || mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      cancelDownload = false;
      worker.cancel();
    }
    return true;
  }
  if (state == SETUP) {
    if (!server) return true;
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) && !server->libbyBusy()) {
      closeServer();
      showList();
      return true;
    }
    routeTouch(mappedInput);
    if (state == SETUP && mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      task == Task::Upload ? transferAnotherWay() : enterAccount();
    }
    return true;
  }
  // Up on the first row refreshes, for readers without touch.
  if (state == State::BROWSING && mappedInput.wasPressed(MappedInputManager::Button::NavPrevious)) {
    refreshArmed = !cursorHidden() && nav.selected == 0;
    return refreshArmed;
  }
  if (refreshArmed && mappedInput.wasReleased(MappedInputManager::Button::NavPrevious)) {
    refreshArmed = false;
    begin(Task::Refresh);
    return true;
  }
  return CatalogActivity::handleCustomInput();
}

void LibbyActivity::onBackButton() {
  if (state == State::ERROR && listLoaded) {
    showList();
  } else {
    finish();
  }
}

bool LibbyActivity::preventAutoSleep() { return state == SETUP || CatalogActivity::preventAutoSleep(); }

void LibbyActivity::buildScreen(UiScreen& screen) {
  const bool list = state == State::BROWSING;
  if (state == State::DOWNLOADING) {
    screenHeader(screen, "Libby");
  } else {
    catalogScreenHeader(screen, renderer, "Libby", list ? fui::bitmapFromIcon(icon_refresh_cw_32) : fui::BitmapRef{},
                        list ? ACTION_REFRESH : fui::NO_ACTION);
  }
  qrRect = {};
  if (state == LINKING) {
    const std::string code = activeCode();
    fui::TextStyle large = screen.theme().titleText;
    large.align = fui::TextAlign::Center;
    large.bold = true;
    fui::TextStyle hint = screen.theme().bodyText;
    hint.align = fui::TextAlign::Center;
    hint.maxLines = 4;
    const int16_t codeHeight = screen.target().lineHeight(large.font);
    const int16_t hintHeight = static_cast<int16_t>(screen.target().lineHeight(hint.font) * 4);
    const int16_t gap = screen.theme().spaceLg;
    const int16_t pad = static_cast<int16_t>(UITheme::getInstance().getMetrics().contentSidePadding);
    const int spare = screen.body().height - codeHeight - gap - hintHeight;
    if (spare > 0) screen.spacer(static_cast<int16_t>(spare / 2));
    screen.target().text(screen.takeTop(codeHeight, gap), code.c_str(), large);
    screen.target().text(screen.takeTop(hintHeight).inset(fui::Insets{0, pad, 0, pad}), tr(STR_LIBBY_LINK_HINT), hint);
    return;
  }
  if (state == SETUP) {
    fui::TextStyle centered = screen.theme().bodyText;
    centered.align = fui::TextAlign::Center;
    centered.maxLines = 4;
    const int16_t line = screen.target().lineHeight(centered.font);
    const int16_t gap = screen.theme().spaceLg;
    const int16_t pad = static_cast<int16_t>(UITheme::getInstance().getMetrics().contentSidePadding);
    const int16_t hintHeight = static_cast<int16_t>(line * 4);
    const bool upload = task == Task::Upload;
    const int16_t buttonHeight = screen.theme().rowHeight;
    const int spare = screen.body().height - hintHeight - QR_SIZE - line - buttonHeight - 3 * gap;
    if (spare > 0) screen.spacer(static_cast<int16_t>(spare / 2));
    screen.target().text(screen.takeTop(hintHeight, gap).inset(fui::Insets{0, pad, 0, pad}),
                         upload ? uploadHint.c_str() : tr(STR_LIBBY_SETUP_HINT), centered);
    const int16_t size =
        static_cast<int16_t>(std::min<int>(QR_SIZE, screen.body().height - line - buttonHeight - 2 * gap));
    const fui::Rect band = screen.takeTop(size, gap);
    qrRect = fui::Rect{static_cast<int16_t>(band.x + (band.width - size) / 2), band.y, size, size};
    screen.target().text(screen.takeTop(line, gap), address.c_str(), centered);
    fui::ButtonProps here;
    here.label = upload ? tr(STR_LIBBY_TRANSFER_OTHER) : tr(STR_LIBBY_ENTER_HERE);
    here.action = upload ? ACTION_TRANSFER : ACTION_SIGN_IN;
    here.styles = screen.theme().button;
    here.styles.normal.border = fui::Paint::solid(fui::Color::Black);
    here.styles.normal.borderWidth = upload ? 0 : 1;
    here.radius = screen.theme().controlRadius;
    screen.button(here, screen.takeTop(buttonHeight).inset(fui::Insets{0, pad, 0, pad}));
    return;
  }
  if (buildStatusScreen(screen, true, true) || !list) return;
  if (items.empty()) {
    screen.centeredText(tr(STR_LIBBY_NO_LOANS), screen.theme().bodyText);
    return;
  }
  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = 2;
  props.balanceWrappedLabelWithValue = false;
  syncListViewport(screen, props);
  screen.list(props);
}

void LibbyActivity::drawFooter() {
  if (state == SETUP && qrRect.width > 0) {
    QrUtils::drawQrCode(renderer, Rect{qrRect.x, qrRect.y, qrRect.width, qrRect.height}, address);
  }
  const char* confirm = "";
  const char* up = "";
  const char* down = "";
  if (state == State::BROWSING) {
    const int selected = nav.selected;
    if (selected >= 0 && selected < listCount() && !rows[selected].hold)
      confirm = rows[selected].path.empty() ? tr(STR_DOWNLOAD) : tr(STR_OPEN);
    up = selected == 0 ? tr(STR_REFRESH) : tr(STR_DIR_UP);
    down = listCount() > 1 ? tr(STR_DIR_DOWN) : "";
  } else if (state == SETUP) {
    confirm = task == Task::Upload ? tr(STR_FILE_TRANSFER) : tr(STR_PLUGIN_SIGN_IN);
  } else if (state == State::ERROR) {
    confirm = tr(STR_RETRY);
  }
  const auto labels =
      mappedInput.mapLabels(state == State::DOWNLOADING ? tr(STR_CANCEL) : tr(STR_BACK), confirm, up, down);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
