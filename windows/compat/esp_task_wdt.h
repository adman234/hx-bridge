#pragma once
// No task watchdog on Windows.
inline void esp_task_wdt_reset() {}
