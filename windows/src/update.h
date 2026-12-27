#pragma once
// Asks GitHub for the newest Windows release (tags win-v1.2.3). It only tells: the user downloads it.
#include <string>

namespace update {

enum class State { Unknown, Checking, UpToDate, Available, NoRelease, Failed };
struct Status {
  State state = State::Unknown;
  std::string version;  // the newest release, when Available
};
Status status();
void check();              // in the background; status() has the result
std::string pageUrl();     // the newest release's page
bool newer(const std::string &a, const std::string &b);  // version a is newer than b

}  // namespace update
