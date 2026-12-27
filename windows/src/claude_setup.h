#pragma once
// Adding HX Bridge to Claude Code, and the copy of the exe that Claude and Windows start.
#include <string>

namespace claude {

enum class State { NoClaude, NotAdded, Added, Outdated };  // Outdated: added, but with another copy or an older one
struct Status {
  State state = State::NoClaude;
  std::string name;  // the entry's name in Claude, when there is one
};
Status status();

// Both run the claude command and take a few seconds: not for the window's thread.
bool add(std::string &message);
bool remove(std::string &message);

// Copies this exe to its permanent place, so the download can be deleted. Returns that path ("" and
// a message if it failed).
std::wstring install(std::string &message);
std::wstring installedPath();

}  // namespace claude
