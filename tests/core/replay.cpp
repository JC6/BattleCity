#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "game.cpp"

static void lineup(int count, bool projectiles) {
  bool any = false;
  for (int i = 0; i < count; i++) {
    if (projectiles ? !shots[i].active : tanks[i].alive != 1)
      continue;
    if (any)
      putchar('.');
    any = true;
    if (projectiles)
      printf("%d%02x%02x%d", i, shots[i].x, shots[i].y, shots[i].dir);
    else
      printf("%d%02x%02x%d", i, tanks[i].x, tanks[i].y, tanks[i].dir);
  }
  putchar(',');
}
static void sample(int tick, bool loop) {
  printf("%u,%d,", ticks, tick);
  lineup(8, false);
  lineup(10, true);
  for (int i = 0; i < players; i++) {
    auto &t = tanks[i];
    printf("%d/%d/%d/%u%c", lives[i], t.alive > 1 && t.alive <= 29 ? 0 : t.stars,
           (t.shield + 63) >> 6, scores[i], i + 1 == players ? ',' : '.');
  }
  for (int i = 0; i < players * 4; i++)
    printf("%d%c", kills[i / 4][i % 4], i + 1 == players * 4 ? ',' : '.');
  u32 h = 2166136261u;
  constexpr int codes[] = {0, 15, 16, 18, 34, 33, 48};
  for (int y = 0; y < 26; y++)
    for (int x = 0; x < 26; x++) {
      u8 tile = terrain(x * 8, y * 8);
      u8 value =
          tile == 1 ? 15 ^ ((missing_bricks[y * 13 + x / 2] >> ((x & 1) * 4)) & 15) : codes[tile];
      h = (h ^ value) * 16777619;
    }
  printf("%d,%d,%08x", 20 - defeated, !!ruined, h);
  if (loop)
    printf(",%d", stage + 1);
  putchar('\n');
}
int main(int argc, char **argv) {
  if (argc != 2)
    return 1;
  bool loop = !strcmp(argv[1], "loop"), video = !strcmp(argv[1], "video");
  game_init(48000);
  unsigned one = 0, two = 0, tick = 0, last = 0, changes = 0, follow = 0;
  while (ticks < 320000) {
    if (!video && phase == Running && mode == FIELD && ticks > 470) {
      if (stage != last) {
        ++changes;
        last = stage;
      }
      if (loop ? changes == 70 && follow++ >= 90 : stage == 1) {
        printf("%u,end,%s\n", ticks, loop ? "loop" : "stage-2");
        return 0;
      }
      sample(++tick, loop);
    }
    if (ticks && scanf("%2x%2x", &one, &two) != 2)
      one = two = 0;
    game_step(one, two);
    if (!valid()) {
      fprintf(stderr, "State rejected at frame %u\n", ticks);
      return 1;
    }
    if (video) {
      const auto image = game_framebuffer(0);
      u32 h = 2166136261u;
      for (int i = 8 * 256; i < 232 * 256; i++)
        h = (h ^ (image[i] & 0xffffff)) * 16777619;
      printf("%u\n", h);
      if (ticks > 5500)
        return 0;
    }
    if (!video && tick && phase == ShowPage && page_mode == TITLE) {
      printf("%u,end,title\n", ticks - 4);
      return 0;
    }
  }
  return 1;
}
