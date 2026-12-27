#include "ReaderSession.h"

#include <algorithm>

namespace {
constexpr uint32_t MIN_DWELL_MS = 2000;
constexpr uint32_t MAX_DWELL_MS = 30 * 60 * 1000;
}  // namespace

uint16_t ReaderSession::clampProgress(const int progressBp) {
  return static_cast<uint16_t>(std::clamp(progressBp, 0, 10000));
}

void ReaderSession::noteTurn(const bool forward, const bool succeeded) { pendingForward = forward && succeeded; }

ReaderSession::PageRead ReaderSession::onRenderComplete(const uint32_t monotonicMs, const int64_t sessionEpoch,
                                                        const bool epochFromChip, const int progressBp) {
  PageRead page;
  const uint16_t progress = clampProgress(progressBp);
  const uint32_t elapsedMs = monotonicMs - anchorMs;
  if (pendingForward && hasAnchor && elapsedMs >= MIN_DWELL_MS) {
    page = {elapsedMs, progress > anchorProgress ? static_cast<uint32_t>(progress - anchorProgress) : 0u};
    if (anchorEpoch > 0) {
      if (durationMs == 0) {
        startEpoch = anchorEpoch;
        startChip = anchorChip;
        startProgress = anchorProgress;
        endProgress = anchorProgress;
      }
      durationMs += std::min(elapsedMs, MAX_DWELL_MS);
      endProgress = std::max(endProgress, progress);
    }
  }

  anchorMs = monotonicMs;
  anchorEpoch = sessionEpoch;
  anchorChip = epochFromChip;
  anchorProgress = progress;
  hasAnchor = true;
  pendingForward = false;
  return page;
}

void ReaderSession::reset() { *this = ReaderSession{}; }
