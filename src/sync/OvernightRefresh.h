#pragma once

#include <functional>

// Brings News and the Libby lists up to date while nobody is reading. Needs Wi-Fi.
namespace overnight {

// Returns once done, or soon after `stop` says to give up. What was fetched by then is kept.
void refresh(const std::function<bool()>& stop);

}  // namespace overnight
