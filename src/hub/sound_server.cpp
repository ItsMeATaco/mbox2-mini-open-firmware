#include "hub/sound_server.h"

#include <dlfcn.h>
#include <pulse/pulseaudio.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace {

#define PULSE(X) \
  X(pa_threaded_mainloop_new) X(pa_threaded_mainloop_free) X(pa_threaded_mainloop_start) X(pa_threaded_mainloop_stop) \
  X(pa_threaded_mainloop_lock) X(pa_threaded_mainloop_unlock) X(pa_threaded_mainloop_get_api) X(pa_context_new) \
  X(pa_context_connect) X(pa_context_disconnect) X(pa_context_unref) X(pa_context_get_state) \
  X(pa_context_get_server_info) X(pa_context_get_sink_info_list) X(pa_context_get_source_info_list) X(pa_operation_unref) X(pa_proplist_gets) \
  X(pa_stream_new) X(pa_stream_connect_record) X(pa_stream_set_read_callback) X(pa_stream_peek) X(pa_stream_drop) \
  X(pa_stream_disconnect) X(pa_stream_unref) X(pa_stream_get_state)

struct Library {
#define X(name) decltype(&::name) name = nullptr;
  PULSE(X)
#undef X
  bool ok = false;
  Library() {
    void* handle = dlopen("libpulse.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!handle) return;
    ok = true;
#define X(name) ok = (name = reinterpret_cast<decltype(name)>(dlsym(handle, #name))) != nullptr && ok;
    PULSE(X)
#undef X
  }
};

const Library& Pa() {
  static const Library library;
  return library;
}

using Clock = std::chrono::steady_clock;

}  // namespace

struct SoundServer::State {
  struct Stream {
    pa_stream* stream = nullptr;
    std::string name, open_name;  // the source found, and the one the stream records
    uint32_t rate = 48000, open_rate = 48000;
    std::string found;  // while a listing runs
    uint32_t found_rate = 48000;
    bool wanted = false, monitor = false;
    std::vector<float> audio;  // from the server's thread, under `mutex`
  };

  std::mutex mutex;
  pa_threaded_mainloop* loop = nullptr;
  pa_context* context = nullptr;
  int card = -1;
  uint32_t rate_in_use = 0;  // the Mbox's, in either direction; 0 = neither is open
  // The Mbox has one clock, and refuses a second rate while the other direction is open. PipeWire runs everything at one
  // rate. PulseAudio picks one for each direction when it opens it, so inputs open at 44.1 kHz would keep a 48 kHz video
  // from playing at all. It doesn't change the rate of an output that's being recorded, so there the output is opened
  // first and held, and the inputs follow its rate.
  enum class Server { Unknown, PulseAudio, PipeWire } server = Server::Unknown;
  Stream input, output;
  Clock::time_point last_output{}, last_read{};
  std::vector<float> taken;

  static bool OnCard(pa_proplist* list, const char* name, int card) {
    const char* value = Pa().pa_proplist_gets(list, "alsa.card");
    if (!value) value = Pa().pa_proplist_gets(list, "api.alsa.pcm.card");
    return value ? std::atoi(value) == card : name && std::strstr(name, "Mbox_2_Mini");
  }

  static void OnServer(pa_context*, const pa_server_info* info, void* user) {
    State& s = *static_cast<State*>(user);
    if (info && info->server_name) s.server = std::strstr(info->server_name, "PipeWire") ? Server::PipeWire : Server::PulseAudio;
  }

  static void OnSink(pa_context*, const pa_sink_info* info, int end, void* user) {
    State& s = *static_cast<State*>(user);
    if (end) {
      s.output.name = s.output.found;
      s.output.rate = s.server == Server::PulseAudio && s.rate_in_use ? s.rate_in_use : s.output.found_rate;
    } else if (OnCard(info->proplist, info->name, s.card) && info->monitor_source_name) {
      s.output.found = info->monitor_source_name;
      s.output.found_rate = info->sample_spec.rate;
    }
  }

  static void OnSource(pa_context*, const pa_source_info* info, int end, void* user) {
    State& s = *static_cast<State*>(user);
    if (end) {
      s.input.name = s.input.found;
      s.input.rate = s.server == Server::PulseAudio ? s.output.rate : s.input.found_rate;
    } else if (info->monitor_of_sink == PA_INVALID_INDEX && OnCard(info->proplist, info->name, s.card)) {
      s.input.found = info->name;
      s.input.found_rate = info->sample_spec.rate;
    }
  }

  static void OnAudio(pa_stream* stream, size_t, void* user) {
    auto& [state, own] = *static_cast<std::pair<State*, Stream*>*>(user);
    const void* data = nullptr;
    size_t bytes = 0;
    while (Pa().pa_stream_peek(stream, &data, &bytes) >= 0 && bytes) {
      {
        std::lock_guard lock(state->mutex);
        const size_t samples = bytes / sizeof(float), limit = own->open_rate * 2;  // one second
        if (own->audio.size() > limit) own->audio.clear();
        if (data) {
          const float* first = static_cast<const float*>(data);
          own->audio.insert(own->audio.end(), first, first + samples);
        } else {
          own->audio.resize(own->audio.size() + samples);  // a hole in the recording
        }
      }
      Pa().pa_stream_drop(stream);
    }
  }
  std::pair<State*, Stream*> input_user{this, &input}, output_user{this, &output};

  void CloseStream(Stream* s) {
    if (!s->stream) return;
    Pa().pa_stream_set_read_callback(s->stream, nullptr, nullptr);
    Pa().pa_stream_disconnect(s->stream);
    Pa().pa_stream_unref(s->stream);
    s->stream = nullptr;
    std::lock_guard lock(mutex);
    s->audio.clear();
  }

  // With the loop's lock held.
  void UpdateBoth() {
    if (server == Server::Unknown) return;
    Update(&output, &output_user);
    // Not before the output is open: its rate has to stand first.
    if (server == Server::PulseAudio && input.wanted && !input.stream && !output.name.empty() &&
        !(output.stream && Pa().pa_stream_get_state(output.stream) == PA_STREAM_READY)) {
      return;
    }
    Update(&input, &input_user);
  }

  void Update(Stream* s, std::pair<State*, Stream*>* user) {
    const bool broken = s->stream && !PA_STREAM_IS_GOOD(Pa().pa_stream_get_state(s->stream));
    if (s->stream && (broken || !s->wanted || s->name != s->open_name || s->rate != s->open_rate)) CloseStream(s);
    if (s->stream || !s->wanted || s->name.empty() || Pa().pa_context_get_state(context) != PA_CONTEXT_READY) return;
    const pa_sample_spec spec{PA_SAMPLE_FLOAT32LE, s->rate, 2};
    s->stream = Pa().pa_stream_new(context, s->monitor ? "Output meters" : "Input meters", &spec, nullptr);
    if (!s->stream) return;
    s->open_name = s->name;
    s->open_rate = s->rate;
    pa_buffer_attr buffer;
    std::memset(&buffer, 0xFF, sizeof buffer);
    buffer.fragsize = s->rate / 50 * 2 * sizeof(float);  // 20 ms
    // Watching the output needn't keep the Mbox playing silence, but on PulseAudio it does, to hold the rate (see `server`).
    const int flags = PA_STREAM_DONT_MOVE | PA_STREAM_ADJUST_LATENCY | (s->monitor && server == Server::PipeWire ? PA_STREAM_DONT_INHIBIT_AUTO_SUSPEND : 0);
    Pa().pa_stream_set_read_callback(s->stream, OnAudio, user);
    if (Pa().pa_stream_connect_record(s->stream, s->name.c_str(), &buffer, static_cast<pa_stream_flags_t>(flags)) < 0) CloseStream(s);
  }

  void Disconnect() {
    if (!loop) return;
    Pa().pa_threaded_mainloop_lock(loop);
    CloseStream(&input);
    CloseStream(&output);
    if (context) {
      Pa().pa_context_disconnect(context);
      Pa().pa_context_unref(context);
      context = nullptr;
    }
    server = Server::Unknown;
    Pa().pa_threaded_mainloop_unlock(loop);
  }
};

SoundServer::SoundServer() : state_(std::make_unique<State>()) {
  state_->output.monitor = true;
  if (!Pa().ok) return;
  state_->loop = Pa().pa_threaded_mainloop_new();
  if (state_->loop && Pa().pa_threaded_mainloop_start(state_->loop) < 0) {
    Pa().pa_threaded_mainloop_free(state_->loop);
    state_->loop = nullptr;
  }
}

SoundServer::~SoundServer() {
  if (!state_->loop) return;
  state_->Disconnect();
  Pa().pa_threaded_mainloop_stop(state_->loop);
  Pa().pa_threaded_mainloop_free(state_->loop);
}

void SoundServer::Refresh(int card, uint32_t rate_in_use) {
  State& s = *state_;
  if (!s.loop) return;
  Pa().pa_threaded_mainloop_lock(s.loop);
  const bool lost = s.context && !PA_CONTEXT_IS_GOOD(Pa().pa_context_get_state(s.context));
  Pa().pa_threaded_mainloop_unlock(s.loop);
  if (lost) s.Disconnect();  // the server restarted: connect again

  Pa().pa_threaded_mainloop_lock(s.loop);
  s.card = card;
  s.rate_in_use = rate_in_use;
  if (!s.context) {
    s.context = Pa().pa_context_new(Pa().pa_threaded_mainloop_get_api(s.loop), "Mbox Hub");
    if (s.context && Pa().pa_context_connect(s.context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0) {
      Pa().pa_context_unref(s.context);
      s.context = nullptr;
    }
  }
  const bool ready = s.context && Pa().pa_context_get_state(s.context) == PA_CONTEXT_READY;
  if (card < 0 || !ready) {
    s.input.name.clear();
    s.output.name.clear();
  } else {
    s.input.found.clear();
    s.output.found.clear();
    if (s.server == State::Server::Unknown) {
      if (pa_operation* o = Pa().pa_context_get_server_info(s.context, State::OnServer, &s)) Pa().pa_operation_unref(o);
    }
    if (pa_operation* o = Pa().pa_context_get_sink_info_list(s.context, State::OnSink, &s)) Pa().pa_operation_unref(o);
    if (pa_operation* o = Pa().pa_context_get_source_info_list(s.context, State::OnSource, &s)) Pa().pa_operation_unref(o);
  }
  if (s.context) s.UpdateBoth();
  Pa().pa_threaded_mainloop_unlock(s.loop);
}

void SoundServer::SetWanted(bool inputs, bool output) {
  State& s = *state_;
  if (!s.loop || (s.input.wanted == inputs && s.output.wanted == output)) return;
  Pa().pa_threaded_mainloop_lock(s.loop);
  s.input.wanted = inputs;
  s.output.wanted = output;
  if (s.context) s.UpdateBoth();
  Pa().pa_threaded_mainloop_unlock(s.loop);
}

void SoundServer::Read(float peaks[4], const Tap& output, const Tap& inputs) {
  State& s = *state_;
  std::fill(peaks, peaks + 4, 0.0f);
  const Clock::time_point now = Clock::now();
  auto take = [&](State::Stream* stream, float* peak, const Tap& tap) {
    s.taken.clear();
    {
      std::lock_guard lock(s.mutex);
      s.taken.swap(stream->audio);
    }
    const size_t frames = s.taken.size() / 2;
    for (size_t i = 0; i < frames; ++i) {
      peak[0] = std::max(peak[0], std::fabs(s.taken[2 * i]));
      peak[1] = std::max(peak[1], std::fabs(s.taken[2 * i + 1]));
    }
    if (frames && tap) tap(s.taken.data(), frames, stream->open_rate);
    return frames;
  };
  take(&s.input, peaks, inputs);
  if (take(&s.output, peaks + 2, output)) {
    s.last_output = now;
  } else if (s.output.stream && now - s.last_output > std::chrono::milliseconds(200) && s.last_read != Clock::time_point{}) {
    // An idle output sends nothing: the analysis gets silence, so it falls back instead of freezing.
    const double seconds = std::min(0.25, std::chrono::duration<double>(now - s.last_read).count());
    s.taken.assign(static_cast<size_t>(seconds * s.output.open_rate) * 2, 0.0f);
    if (output && !s.taken.empty()) output(s.taken.data(), s.taken.size() / 2, s.output.open_rate);
  }
  s.last_read = now;
}

bool SoundServer::OutputsFound() const {
  const State& s = *state_;
  if (!s.loop) return false;
  Pa().pa_threaded_mainloop_lock(s.loop);
  const bool found = !s.output.name.empty();
  Pa().pa_threaded_mainloop_unlock(s.loop);
  return found;
}

bool SoundServer::InputsLive() const { return state_->input.stream != nullptr; }

std::wstring SoundServer::OutputNote() const {
  if (!state_->loop) return L"needs PulseAudio, or PipeWire with its PulseAudio part (pipewire-pulse).";
  return OutputsFound() ? L"" : L"the sound server doesn't list the Mbox.";
}

std::wstring SoundServer::InputsNote() const {
  const State& s = *state_;
  if (!s.loop) return OutputNote();
  Pa().pa_threaded_mainloop_lock(s.loop);
  const bool found = !s.input.name.empty();
  Pa().pa_threaded_mainloop_unlock(s.loop);
  return found ? L"" : L"the sound server doesn't list the Mbox's inputs.";
}
