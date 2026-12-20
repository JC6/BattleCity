#include "game.h"
#include "menu.h"
#include <aaudio/AAudio.h>
#include <android/native_window_jni.h>
#include <atomic>
#include <cstring>

namespace {
ANativeWindow *window;
AAudioStream *stream;
constexpr unsigned capacity = 16384;
float audio[capacity];
std::atomic<unsigned> sent, readPos;
std::atomic<bool> discard;
bool primed;
constexpr unsigned rate = 48000;
unsigned retryFrames;

// Single producer on the game thread. Only this callback owns the read cursor.
aaudio_data_callback_result_t output(AAudioStream *, void *, void *buffer, int32_t frames) {
  auto dst = static_cast<float *>(buffer);
  auto write = sent.load(std::memory_order_acquire), read = readPos.load(std::memory_order_relaxed);
  if (discard.exchange(false)) {
    read = write;
    primed = false;
  }
  if (write - read >= rate / 20)
    primed = true;
  if (primed) {
    if (write - read > rate / 8)
      read = write - rate / 15;
    while (frames && read != write) {
      *dst++ = audio[read++ & (capacity - 1)];
      --frames;
    }
  }
  if (frames) {
    memset(dst, 0, frames * sizeof(float));
    primed = false;
  }
  readPos.store(read, std::memory_order_release);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
void openAudio() {
  // A route change can temporarily leave the TV without a usable output.
  retryFrames = 60;
  AAudioStreamBuilder *builder = nullptr;
  if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
    return;
  AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
  AAudioStreamBuilder_setChannelCount(builder, 1);
  AAudioStreamBuilder_setSampleRate(builder, rate);
  AAudioStreamBuilder_setDataCallback(builder, output, nullptr);
  auto result = AAudioStreamBuilder_openStream(builder, &stream);
  AAudioStreamBuilder_delete(builder);
  if (result == AAUDIO_OK) {
    AAudioStream_setBufferSizeInFrames(stream, 3 * AAudioStream_getFramesPerBurst(stream));
    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
      AAudioStream_close(stream);
      stream = nullptr;
    }
  } else
    stream = nullptr;
}
void closeAudio() {
  if (stream) {
    AAudioStream_close(stream);
    stream = nullptr;
  }
  sent = readPos = 0;
  discard = false;
  primed = false;
}
void push() {
  if (!stream) {
    if (retryFrames == 0 || --retryFrames == 0)
      openAudio();
    return;
  }
  auto state = AAudioStream_getState(stream);
  if (state == AAUDIO_STREAM_STATE_DISCONNECTED || state == AAUDIO_STREAM_STATE_STOPPED) {
    closeAudio();
    openAudio();
    return;
  }
  auto write = sent.load(std::memory_order_relaxed);
  auto n = game_audio_count();
  if (write - readPos.load(std::memory_order_acquire) + n > capacity)
    return;
  auto samples = game_audio_read();
  for (unsigned i = 0; i < n; ++i)
    audio[write++ & (capacity - 1)] = samples[i];
  sent.store(write, std::memory_order_release);
}
void draw_frame(uint32_t *dst, int stride, int picture) {
  const auto *src = game_framebuffer(picture & 2);
  for (int y = 0; y < 240; y++) {
    auto row = dst + stride * y;
    if (!(picture & 1))
      memcpy(row, src + y * 256, 1024);
    else
      for (int x = 0; x < 256; x++) {
        // A small separable horizontal low-pass filter before hardware scaling.
        int p = y * 256 + x;
        auto a = src[p - (x > 0)], v = src[p], c = src[p + (x < 255)];
        auto avg = [&](uint32_t mask) {
          return (((a & mask) + 2 * (v & mask) + (c & mask)) >> 2) & mask;
        };
        row[x] = 0xff000000 | avg(0xff00ff) | avg(0xff00);
      }
  }
}
void present(int picture) {
  if (!window)
    return;
  ANativeWindow_Buffer b;
  if (ANativeWindow_lock(window, &b, nullptr))
    return;
  if (b.width == 256 && b.height == 240 && b.format == WINDOW_FORMAT_RGBA_8888) {
    draw_frame(static_cast<uint32_t *>(b.bits), b.stride, picture);
  }
  ANativeWindow_unlockAndPost(window);
}
} // namespace
#define JNI_METHOD(ret, name)                                                                      \
  extern "C" JNIEXPORT ret JNICALL Java_org_jiangc_bc_GameActivity_##name
JNI_METHOD(void, init)(JNIEnv *, jclass) {
  game_init(rate);
  game_menu(Close, 0, 0);
}
JNI_METHOD(void, attach)(JNIEnv *env, jclass, jobject surface) {
  if (window)
    ANativeWindow_release(window);
  window = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  if (window)
    ANativeWindow_setBuffersGeometry(window, 256, 240, WINDOW_FORMAT_RGBA_8888);
}
JNI_METHOD(void, sound)(JNIEnv *, jclass, jboolean enabled) {
  if (enabled) {
    if (!stream)
      openAudio();
  } else
    closeAudio();
}
JNI_METHOD(int, advance)(JNIEnv *, jclass, jint frames, jint buttons, jint held, jint picture) {
  for (int i = 0; i < frames; i++) {
    int mask = i == 0 ? buttons : held;
    game_step(mask, mask >> 8);
    push();
  }
  present(picture);
  return game_active();
}
JNI_METHOD(int, command)(JNIEnv *, jclass, jint key, jint used, jint locked) {
  int action = game_menu(key, used, locked);
  if (action == Reset)
    game_reset();
  return menu_state() | (action << 16);
}
JNI_METHOD(int, rewind)(JNIEnv *, jclass) {
  if (!game_rewind())
    return -1;
  discard = true;
  return game_active();
}
JNI_METHOD(jfloatArray, layout)
(JNIEnv *env, jclass, jint mode, jint picture, jint wall, jint used, jint locked, jfloat aspect,
 jboolean nintendo) {
  auto list = menu_layout(mode, picture, wall, used, locked, aspect, nintendo ? Nintendo : Gamepad);
  int length = 1 + 9 * int(list[0]);
  auto result = env->NewFloatArray(length);
  if (result)
    env->SetFloatArrayRegion(result, 0, length, list);
  return result;
}
JNI_METHOD(jbyteArray, snapshot)(JNIEnv *env, jclass) {
  auto data = game_save();
  int size = game_save_size();
  auto result = env->NewByteArray(size);
  if (result)
    env->SetByteArrayRegion(result, 0, size, reinterpret_cast<const jbyte *>(data));
  return result;
}
JNI_METHOD(jbyteArray, frame)(JNIEnv *env, jclass, jint picture) {
  auto result = env->NewByteArray(256 * 240 * 4);
  if (!result)
    return nullptr;
  auto bytes = env->GetByteArrayElements(result, nullptr);
  if (!bytes)
    return nullptr;
  draw_frame(reinterpret_cast<uint32_t *>(bytes), 256, picture);
  env->ReleaseByteArrayElements(result, bytes, 0);
  return result;
}
JNI_METHOD(jboolean, restore)(JNIEnv *env, jclass, jbyteArray data) {
  if (!data)
    return false;
  auto size = env->GetArrayLength(data);
  if (unsigned(size) != game_save_size())
    return false;
  auto buffer = game_save();
  env->GetByteArrayRegion(data, 0, size, reinterpret_cast<jbyte *>(buffer));
  return game_load(buffer, size);
}
