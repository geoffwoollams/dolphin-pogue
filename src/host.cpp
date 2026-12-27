#include "host.h"

#include "core.h"

#include "AudioCommon/Mixer.h"
#include "AudioCommon/SoundStream.h"
#include "Common/Logging/LogManager.h"
#include "Common/MsgHandler.h"
#include "Core/Config/MainSettings.h"
#include "Core/Host.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <mutex>

namespace pogue {

namespace {

std::atomic<bool> s_stopped{false}, s_focus{true}, s_card_failed{false}, s_ending{false};
std::atomic<int> s_cards_busy{0};
std::atomic<uint32_t> s_asked{0}, s_gaps{0};
std::atomic<int> s_saved{-1}, s_loaded{-1}; // 1: it worked

// A game that does the same odd thing at every frame would fill the disk
class CoreLog : public Common::Log::LogListener
{
public:
  void Log(Common::Log::LogLevel level, const char* line) override
  {
    std::lock_guard lock(lock_);
    if (lines_ >= MOST) return;
    // "00:12:345 File.cpp:12 N[TYPE]: ...": the time and the place in the source don't tell a player anything
    const char* text = std::strchr(line, '[');
    const std::string now = text ? text : line;
    if (now == last_)
    {
      ++again_;
      return;
    }
    if (again_) pogue::Log("core: (%d times more)", again_), again_ = 0;
    last_ = now;
    pogue::Log("%s: %s", level == Common::Log::LogLevel::LERROR ? "core error" : "core", now.c_str());
    if (++lines_ == MOST) pogue::Log("core: nothing more is written down");
  }

private:
  static constexpr int MOST = 3000;
  std::mutex lock_;
  std::string last_;
  int again_ = 0, lines_ = 0;
};

bool Alert(const char*, const char* text, bool, Common::MsgType)
{
  Log("core alert: %s", text);
  return true; // (where it asks something, whether to go on)
}

class SdlSound final : public SoundStream
{
public:
  ~SdlSound() override
  {
    if (stream_) SDL_DestroyAudioStream(stream_);
  }
  bool Init() override
  {
    if (!SDL_WasInit(SDL_INIT_AUDIO)) return false; // (StartSound has said why)
    surround_ = Config::Get(Config::MAIN_DPL2_DECODER);
    SDL_AudioSpec spec{surround_ ? SDL_AUDIO_F32 : SDL_AUDIO_S16, surround_ ? 6 : 2, int(m_mixer->GetSampleRate())};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Fill, this);
    if (!stream_) Log("error no sound: %s", SDL_GetError());
    return stream_;
  }
  bool SetRunning(bool running) override
  {
    return running ? SDL_ResumeAudioStreamDevice(stream_) : SDL_PauseAudioStreamDevice(stream_);
  }
  void SetVolume(int percent) override { SDL_SetAudioStreamGain(stream_, float(percent) / 100); }

private:
  static void SDLCALL Fill(void* self, SDL_AudioStream* stream, int more, int)
  {
    SdlSound& sound = *static_cast<SdlSound*>(self);
    const size_t frame = sound.surround_ ? 6 * sizeof(float) : 2 * sizeof(int16_t);
    alignas(16) uint8_t buffer[6 * sizeof(float) * 512];
    while (more > 0)
    {
      const size_t frames = std::min<size_t>((size_t(more) + frame - 1) / frame, 512);
      size_t mixed;
      if (sound.surround_) mixed = sound.m_mixer->MixSurround(reinterpret_cast<float*>(buffer), frames);
      else mixed = sound.m_mixer->Mix(reinterpret_cast<int16_t*>(buffer), frames);
      ++s_asked;
      if (mixed < frames) ++s_gaps;
      SDL_PutAudioStreamData(stream, buffer, int(frames * frame));
      more -= int(frames * frame);
    }
  }

  SDL_AudioStream* stream_ = nullptr;
  bool surround_ = false;
};

std::optional<bool> Take(std::atomic<int>& from)
{
  const int value = from.exchange(-1);
  if (value < 0) return {};
  return value == 1;
}

} // namespace

std::unique_ptr<SoundStream> MakeSound() { return std::make_unique<SdlSound>(); }
void CardWriting() { ++s_cards_busy; }
void CardWritten(bool worked) { s_card_failed = !worked, --s_cards_busy; }
void LeftForMenu() { s_stopped = true; }
// (not every file system has fsync)
bool OnDisk(int file) { return s_ending || fsync(file) == 0 || errno == EINVAL || errno == ENOSYS; }
void StateSaved(const std::string&, bool worked) { s_saved = worked; }
void StateLoaded(bool worked) { s_loaded = worked; }

namespace host {

void End() { s_ending = true; }

void TakeMessages()
{
  using namespace Common::Log;
  LogManager* log = LogManager::GetInstance();
  log->EnableListener(LogListener::FILE_LISTENER, false);
  log->RegisterListener(LogListener::CONSOLE_LISTENER, std::make_unique<CoreLog>());
  log->EnableListener(LogListener::CONSOLE_LISTENER, true);
  log->SetConfigLogLevel(LogLevel::LWARNING);
  for (int type = 0; type <= int(LAST_LOG_TYPE); ++type) log->SetEnable(LogType(type), true);
  log->SetEnable(LogType::FILEMON, false);
  Common::RegisterMsgAlertHandler(Alert);
}

void StartSound()
{
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) Log("error no sound: %s", SDL_GetError());
}

bool GameStopped() { return s_stopped; }
void Sound(uint32_t* asked, uint32_t* gaps) { *asked = s_asked.exchange(0), *gaps = s_gaps.exchange(0); }
void SetFocus(bool focus) { s_focus = focus; }
bool CardFailed() { return s_card_failed; }
bool CardBusy() { return s_cards_busy > 0; }
std::optional<bool> Saved() { return Take(s_saved); }
std::optional<bool> Loaded() { return Take(s_loaded); }

} // namespace host
} // namespace pogue

// ---- Dolphin's Host.h

std::vector<std::string> Host_GetPreferredLocales() { return {}; }
bool Host_UIBlocksControllerState() { return false; }
bool Host_RendererHasFocus() { return pogue::s_focus; }
bool Host_RendererHasFullFocus() { return pogue::s_focus; }
bool Host_RendererIsFullscreen() { return false; }
bool Host_TASInputHasFocus() { return false; }
void Host_Message(HostMessageID id)
{
  if (id == HostMessageID::WMUserStop) pogue::s_stopped = true;
}
void Host_PPCSymbolsChanged() {}
void Host_PPCBreakpointsChanged() {}
void Host_RequestRenderWindowSize(int, int) {}
void Host_UpdateDisasmDialog() {}
void Host_JitCacheInvalidation() {}
void Host_JitProfileDataWiped() {}
void Host_UpdateTitle(const std::string&) {}
void Host_YieldToUI() {}
void Host_TitleChanged() {}
void Host_UpdateDiscordClientID(const std::string&) {}
bool Host_UpdateDiscordPresenceRaw(const std::string&, const std::string&, const std::string&, const std::string&, const std::string&, const std::string&,
                                   int64_t, int64_t, int, int)
{
  return false;
}
std::unique_ptr<GBAHostInterface> Host_CreateGBAHost(std::weak_ptr<HW::GBA::Core>) { return nullptr; }
