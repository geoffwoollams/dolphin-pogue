#include "lan.h"

#include "core.h"
#include "net.h"
#include "peers.h"

#include <SDL3/SDL_timer.h>
#include <arpa/inet.h>
#include <sys/random.h>
#include <unistd.h>
#include <xxhash.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>

// Each message: MAGIC, its kind, the sender's number, the group it keeps to, and the game. A greeting says that the copy is there.
// Behind that it has a word that only the one it is for gets (0 in one for everybody), the word that this one told the sender (0
// if none came yet), and the address it is sent to. A copy is believed once it says its word back: so nobody else can take its
// place by repeating its greetings, or have frames sent to somebody who never asked for them. A frame has what the game's network
// adapter sent behind it, and is taken only from a copy that greeted before, from the same address.

namespace pogue::lan {

namespace {

constexpr uint32_t MAGIC = 0x324E4C47; // "GLN2"
enum Kind : uint8_t { GREETING = 1, FRAME, GOODBYE };
constexpr size_t MOST_PEERS = 16;
constexpr int MOST_ANSWERS = 1000; // to greetings, in GREET_EACH
constexpr uint64_t GREET_EACH = 200, FORGET = 10000, PLAYING = 3000; // milliseconds
constexpr size_t SHORTEST = 14;

using Mac = std::array<uint8_t, 6>;
struct Peer
{
  uint64_t id;
  uint64_t word; // what it wants to hear back
  net::Address at;
  uint64_t heard, greeted; // when
  int nearness;
  Mac mac{};
};

Setup s_setup;
uint64_t s_id, s_group, s_game;
uint64_t s_secret; // nobody else knows it
int s_answers;
std::mutex s_lock; // the peers, and the socket
std::vector<Peer> s_peers;
std::atomic<uint64_t> s_came{0};
std::atomic<bool> s_run{false};
void (*s_arrived)(const uint8_t*, size_t) = nullptr;
std::thread s_thread;

uint64_t Mix(uint64_t from, std::string_view text)
{
  for (const char c : text) from = (from ^ uint8_t(c)) * 0x100000001B3ull;
  return from;
}

// Copies that one program started belong together, if it wants that: its process group on this computer since it was started
uint64_t Group()
{
  const auto boot = ReadFile("/proc/sys/kernel/random/boot_id", 64);
  const uint64_t group = Mix(0xCBF29CE484222325ull, boot ? std::string_view(reinterpret_cast<const char*>(boot->data()), boot->size()) : "");
  return Mix(group, std::to_string(getpgrp())) | 1;
}

net::Writer Message(Kind kind)
{
  net::Writer message;
  message.Put(MAGIC).Put(uint8_t(kind)).Put(s_id).Put(s_group).Put(s_game);
  return message;
}

uint64_t Word(const net::Address& to, uint64_t id)
{
  const uint64_t about[] = {to.sin_addr.s_addr, to.sin_port, id};
  return XXH64(about, sizeof about, s_secret);
}

// To one copy, or to everybody
void Greet(const net::Address* to, uint64_t id, uint64_t back)
{
  net::Writer greeting = Message(GREETING);
  greeting.Put(to ? Word(*to, id) : uint64_t(0)).Put(back).Put(to ? to->sin_addr.s_addr : 0u).Put(to ? to->sin_port : uint16_t(0));
  if (to) net::Send(*to, greeting.data);
  else net::SendToAll(greeting.data);
}

std::string Text(const net::Address& at)
{
  char address[INET_ADDRSTRLEN] = "";
  inet_ntop(AF_INET, &at.sin_addr, address, sizeof address);
  return std::string(address) + ":" + std::to_string(ntohs(at.sin_port));
}

Peer* Find(uint64_t id)
{
  for (Peer& peer : s_peers)
    if (peer.id == id) return &peer;
  return nullptr;
}

// Whether a greeting came straight from who said it: one that somebody near passes on was sent to them. (Further away a router may
// have changed the address)
bool Straight(const net::Address& from, const net::Address& to)
{
  return !net::Nearness(from) || (net::Nearness(to) == 2 && ntohs(to.sin_port) == net::Port());
}

void Greeted(uint64_t id, uint64_t word, uint64_t back, const net::Address& from, uint64_t now)
{
  Peer* peer = Find(id);
  if (back != Word(from, id))
  {
    // It hasn't heard from here yet, at that address. (To everybody it says the same for ever, also to those it knows)
    if ((!peer || word || !net::Same(peer->at, from)) && ++s_answers <= MOST_ANSWERS) Greet(&from, id, word);
    return;
  }
  if (!peer)
  {
    if (s_peers.size() >= MOST_PEERS) return;
    s_peers.push_back({id, word, from, now, 0, net::Nearness(from)});
    peer = &s_peers.back();
    Log("lan: found %s", Text(from).c_str());
  }
  else if (!net::Same(peer->at, from))
  {
    // It can be reached in more than one way: the nearest is kept while it works
    const int nearness = net::Nearness(from);
    if (nearness <= peer->nearness && now - peer->heard < 2000) return;
    peer->at = from, peer->nearness = nearness;
  }
  peer->heard = now, peer->word = word;
  // It may not have found this one: only one of two may be able to
  if (now - peer->greeted < GREET_EACH) return;
  peer->greeted = now;
  Greet(&from, id, word);
}

// A frame to give to the game, or nothing
bool Take(const std::vector<uint8_t>& message, const net::Address& from, std::vector<uint8_t>* frame)
{
  net::Reader read(message);
  const uint32_t magic = read.Get<uint32_t>();
  const uint8_t kind = read.Get<uint8_t>();
  const uint64_t id = read.Get<uint64_t>(), group = read.Get<uint64_t>(), game = read.Get<uint64_t>();
  if (!read.Good() || magic != MAGIC || !id || id == s_id || group != s_group || game != s_game) return false;
  const uint64_t now = SDL_GetTicks();
  if (kind == GREETING)
  {
    const uint64_t word = read.Get<uint64_t>(), back = read.Get<uint64_t>();
    net::Address to{};
    to.sin_addr.s_addr = read.Get<uint32_t>(), to.sin_port = read.Get<uint16_t>();
    if (read.Good() && !read.Left() && (word ? Straight(from, to) : !back)) Greeted(id, word, back, from, now);
    return false;
  }
  Peer* const peer = Find(id);
  if (!peer || peer->at.sin_addr.s_addr != from.sin_addr.s_addr || peer->at.sin_port != from.sin_port) return false;
  if (kind == GOODBYE && !read.Left())
  {
    Log("lan: %s left", Text(from).c_str());
    s_peers.erase(s_peers.begin() + (peer - s_peers.data()));
    return false;
  }
  if (kind != FRAME || read.Left() < SHORTEST || read.Left() > LONGEST_FRAME) return false;
  const uint8_t* const data = read.Rest();
  // An address of a single adapter, which no two copies have
  if (data[6] & 1) return false;
  peer->heard = now;
  std::copy_n(data + 6, 6, peer->mac.begin());
  s_came = now;
  frame->assign(data, data + read.Left());
  return true;
}

void Run()
{
  uint64_t greeted = 0;
  std::vector<uint8_t> message, frame;
  while (s_run)
  {
    net::Wait(20);
    for (int i = 0; i < 256; ++i)
    {
      frame.clear();
      {
        std::lock_guard lock(s_lock);
        net::Address from;
        if (!net::Receive(&message, &from)) break;
        if (!Take(message, from, &frame)) continue;
      }
      s_arrived(frame.data(), frame.size());
    }
    const uint64_t now = SDL_GetTicks();
    if (greeted && now - greeted < GREET_EACH) continue;
    greeted = now;
    std::lock_guard lock(s_lock);
    std::erase_if(s_peers, [&](const Peer& peer) {
      if (now - peer.heard < FORGET) return false;
      Log("lan: nothing more from %s", Text(peer.at).c_str());
      return true;
    });
    s_answers = 0;
    // Once others are there, seldom enough not to be in a match's way
    static uint64_t looked = 0;
    if (s_peers.empty() || now - looked >= 2000) looked = now, Greet(nullptr, 0, 0);
    for (Peer& peer : s_peers)
      if (now - peer.greeted >= 1000) peer.greeted = now, Greet(&peer.at, peer.id, peer.word);
  }
}

void Unplug()
{
  if (!s_run.exchange(false)) return;
  s_thread.join();
  std::lock_guard lock(s_lock);
  for (const Peer& peer : s_peers) net::Send(peer.at, Message(GOODBYE).data);
  s_peers.clear();
  net::Close();
  Log("lan: closed");
}

} // namespace

void Start(const Setup& setup)
{
  s_setup = setup;
  uint64_t random[2];
  if (getrandom(random, sizeof random, 0) != ssize_t(sizeof random)) random[0] = SDL_GetTicksNS() ^ uint64_t(getpid()) << 32, random[1] = random[0] * 0x9E3779B97F4A7C15ull;
  s_id = random[0] | 1; // never 0
  s_secret = random[1];
  s_group = setup.only_group ? Group() : 0;
  s_game = Mix(0xCBF29CE484222325ull, setup.game);
}

void Stop() { Unplug(); }

bool Playing()
{
  // (what it sent doesn't count: a console paused by the menu before the others came sends nothing, and has to go on to answer)
  const uint64_t now = SDL_GetTicks(), came = s_came;
  return came && now - std::min(now, came) < PLAYING;
}

void Plug(void (*arrived)(const uint8_t*, size_t))
{
  Unplug();
  if (!arrived) return;
  {
    std::lock_guard lock(s_lock);
    if (!net::Open(s_setup.peers)) return;
  }
  s_arrived = arrived;
  s_run = true;
  s_thread = std::thread(Run);
}

void SendFrame(const uint8_t* frame, size_t size)
{
  if (!s_run || size < SHORTEST || size > LONGEST_FRAME) return;
  net::Writer message = Message(FRAME);
  message.data.insert(message.data.end(), frame, frame + size);
  std::lock_guard lock(s_lock);
  const Peer* only = nullptr;
  if (!(frame[0] & 1))
    for (const Peer& peer : s_peers)
      if (std::equal(peer.mac.begin(), peer.mac.end(), frame)) only = &peer;
  for (const Peer& peer : s_peers)
    if (!only || only == &peer) net::Send(peer.at, message.data);
}

} // namespace pogue::lan
