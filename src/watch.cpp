#include "watch.h"

#include "common.h"
#include "host.h"

#include <SDL3/SDL_events.h>

#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <mutex>
#include <thread>

namespace pogue::watch {

namespace {

// Seconds. A memory card is on its way to the disk within two of them after the game's last change to it
constexpr int PATIENCE = 3, LONGEST = 7;
// Milliseconds
constexpr int STUCK = 1000, STEP = 100;

std::atomic<bool> s_ending, s_arrived;
std::atomic<int> s_waited;

// Held by the window's thread, but for when it is Away
std::mutex s_desktop;
std::atomic<uint32_t> s_away; // which time it is, 0: it isn't
std::atomic<bool (*)()> s_wants_out;

static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<int>::is_always_lock_free);

// Once a second from End() on, until the window's thread arrives (so time the whole program was stopped for doesn't count)
void Ring(int)
{
  const int error = errno;
  if (s_arrived) return;
  const int waited = ++s_waited;
  if (waited >= PATIENCE && (!host::CardBusy() || waited >= LONGEST))
  {
    // The window's thread may hold any lock there is, malloc's too: only what a signal handler may do
    static const char log[] = "error ended by force: the window's thread doesn't answer\n";
    [[maybe_unused]] const ssize_t wrote = write(LogFile(), log, sizeof log - 1);
    _exit(0);
  }
  alarm(1);
  errno = error;
}

void WatchDesktop(uint32_t time)
{
  for (int waited = 0; s_away == time && !s_ending; waited += STEP)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(STEP));
    if (waited < STUCK || !s_desktop.try_lock()) continue;
    // Still the same wait? The events stay where they are, for the window's thread if it comes back
    const auto wants_out = s_wants_out.load();
    if (s_away == time && !s_ending && wants_out)
    {
      SDL_PumpEvents();
      if (wants_out()) End();
    }
    s_desktop.unlock();
  }
}

} // namespace

void Start()
{
  s_desktop.lock();
  struct sigaction ring{};
  ring.sa_handler = Ring;
  ring.sa_flags = SA_RESTART;
  sigaction(SIGALRM, &ring, nullptr);
}

void End()
{
  if (!s_ending.exchange(true)) alarm(1);
}

void Arrived()
{
  s_ending = s_arrived = true;
  alarm(0);
}

Away::Away()
{
  static uint32_t times = 0;
  if (++times == 0) ++times;
  s_away = times;
  s_desktop.unlock();
  // A thread for this wait only. Signals are for the others
  sigset_t all, before;
  sigfillset(&all);
  for (const int crash : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL}) sigdelset(&all, crash);
  pthread_sigmask(SIG_SETMASK, &all, &before);
  pthread_t thread; // (where there can't be one, nobody looks)
  const auto watch = [](void* time) -> void* { return WatchDesktop(uint32_t(uintptr_t(time))), nullptr; };
  if (!pthread_create(&thread, nullptr, watch, reinterpret_cast<void*>(uintptr_t(times)))) pthread_detach(thread);
  pthread_sigmask(SIG_SETMASK, &before, nullptr);
}

Away::~Away()
{
  s_desktop.lock();
  s_away = 0;
}

void Look(bool (*wants_out)()) { s_wants_out = wants_out; }

} // namespace pogue::watch
