#include "game.cpp"
#include <cstdio>

// The two builds exchange checksums only for differential testing. The rules
// below do not depend on a previous build or its frame numbers.
int main(int argc, char **argv) {
  if (argc != 2) return 1;
  const bool loop = !strcmp(argv[1], "loop"), demo_run = !strcmp(argv[1], "demo");
  const int ports = !strcmp(argv[1], "coop") ? 2 : 1;
  int completed = 0, fights = 0, previews = 0, losses = 0;
  game_init(48000);
  for (int f = 0;; ++f) {
    int a = f ? getchar() : 0, b = f ? getchar() : 0;
    if (a < 0 && b < 0) break;
    if (b < 0) return 1;
    game_step(a,b);
    if (!valid() || ticks != unsigned(f+1)) {
      fprintf(stderr, "%s invalid state at %d\n", argv[1], f);
      return 1;
    }
    if (demo) {
      ++previews;
    } else if (phase == Running && mode == FIELD) {
      if (players != ports || stage != completed % 70 || spawned > 20 || defeated > spawned ||
          scores[0] % 100 || scores[1] % 100) {
        fprintf(stderr, "%s battle invariant at %d, stage %d\n", argv[1], f, stage+1);
        return 1;
      }
      ++fights;
    } else if (phase == ShowPage && !elapsed && page_mode == RESULT) {
      if (defeated != 20 || base_state != 0x80 || !(lives[0] || lives[1])) return 1;
      ++completed;
    } else if (phase == ShowPage && !elapsed && page_mode == OVER) {
      if (base_state == 0x80 && (lives[0] || lives[1])) return 1;
      ++losses;
    }
    // game_save ends in a little-endian checksum covering the full state,
    // including the visible tile map, sprite table, palette and audio state.
    const u8 *saved = game_save();
    fwrite(saved + game_save_size() - 4, 1, 4, stdout);
    if (!loop) {
      const auto pixels = game_framebuffer(0);
      u32 frame_hash = 2166136261u;
      for (int j = 0; j < 256 * 240; ++j)
        frame_hash = (frame_hash ^ pixels[j]) * 16777619u;
      fwrite(&frame_hash, 4, 1, stdout);
    }
  }
  const bool finish = ports == 2 ? losses == 1 : completed == (loop ? 70 : 1);
  if (demo_run ? previews < 1000 : (!fights || !finish)) {
    fprintf(stderr, "%s incomplete: %d wins, %d demo frames\n", argv[1], completed, previews);
    return 1;
  }
}
