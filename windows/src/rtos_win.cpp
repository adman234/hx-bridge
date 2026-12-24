// FreeRTOS, Arduino time and ESP stand-ins on top of the C++ standard library.
#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "Arduino.h"
#include "platform_win.h"

static const auto t0 = std::chrono::steady_clock::now();

uint32_t millis() {
  return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}
uint32_t micros() {
  return (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
}
void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

SerialStub Serial;
EspStub ESP;
void EspStub::restart() { win::restartSelf(); }

// A counting semaphore with a maximum of 1 serves as both the mutex and the binary semaphore (the
// bridge never takes its mutex recursively).
struct RtosSem {
  std::mutex m;
  std::condition_variable cv;
  int count;
};

static bool waitFor(std::unique_lock<std::mutex> &l, std::condition_variable &cv, TickType_t ticks,
                    const std::function<bool()> &ready) {
  if (ticks == portMAX_DELAY) {
    cv.wait(l, ready);
    return true;
  }
  return cv.wait_for(l, std::chrono::milliseconds(ticks), ready);
}

SemaphoreHandle_t xSemaphoreCreateMutex() { return new RtosSem{{}, {}, 1}; }
SemaphoreHandle_t xSemaphoreCreateBinary() { return new RtosSem{{}, {}, 0}; }

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks) {
  std::unique_lock<std::mutex> l(s->m);
  if (!waitFor(l, s->cv, ticks, [s] { return s->count > 0; })) return pdFALSE;
  s->count--;
  return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s) {
  {
    std::lock_guard<std::mutex> l(s->m);
    if (s->count >= 1) return pdFALSE;
    s->count++;
  }
  s->cv.notify_one();
  return pdTRUE;
}

struct RtosQueue {
  std::mutex m;
  std::condition_variable cv;
  std::deque<std::vector<uint8_t>> items;
  size_t cap, size;
};

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t itemSize) {
  auto *q = new RtosQueue;
  q->cap = length;
  q->size = itemSize;
  return q;
}

BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks) {
  {
    std::unique_lock<std::mutex> l(q->m);
    if (!waitFor(l, q->cv, ticks, [q] { return q->items.size() < q->cap; })) return pdFALSE;
    q->items.emplace_back((const uint8_t *)item, (const uint8_t *)item + q->size);
  }
  q->cv.notify_all();
  return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks) {
  {
    std::unique_lock<std::mutex> l(q->m);
    if (!waitFor(l, q->cv, ticks, [q] { return !q->items.empty(); })) return pdFALSE;
    memcpy(item, q->items.front().data(), q->size);
    q->items.pop_front();
  }
  q->cv.notify_all();
  return pdTRUE;
}

BaseType_t xQueueReset(QueueHandle_t q) {
  std::lock_guard<std::mutex> l(q->m);
  q->items.clear();
  return pdPASS;
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t, void *arg, UBaseType_t prio, TaskHandle_t *handle,
                                   BaseType_t) {
  std::thread t([fn, arg, prio] {
    if (prio >= 5) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);  // the protocol task
    fn(arg);
  });
  if (handle) *handle = (TaskHandle_t)t.native_handle();
  t.detach();
  (void)name;
  return pdPASS;
}
