#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "game.cpp"
#include "menu.h"

#define REQUIRE(expr)                                                                              \
  do {                                                                                             \
    if (!(expr)) {                                                                                 \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr);                                   \
      exit(1);                                                                                     \
    }                                                                                              \
  } while (0)
static void catalogue() {
  for (int i = 0; i < 35; i++) {
    for (int k = 0; k < 169; k++)
      putchar((maps[i][k / 2] >> (4 * (k % 2))) & 15);
    for (int k = 0; k < 20; k++)
      putchar((enemies[i][k / 4] >> (2 * (k % 4))) & 3);
    for (int k = 0; k < 4; k++)
      putchar(enemy_groups[i][k]);
  }
}
static void poses_test() {
  game_reset();
  for (int slot = 0; slot < 3; slot++)
    for (int grade = 0; grade < 4; grade++)
      for (int dir = 0; dir < 4; dir++)
        for (int step = 0; step < 2; step++) {
          for (int scene = 0; scene < 4; scene++) {
            memset(tanks, 0, sizeof tanks);
            Tank &t = tanks[slot];
            t.x = t.y = scene == 2 ? 192 : 80;
            t.dir = dir;
            t.alive = t.hp = 1;
            if (slot < 2)
              t.stars = grade;
            else
              t.kind = grade;
            has_trees = scene == 1;
            shield_sprites = has_trees ? 1 << slot : 0;
            board[70] = has_trees ? 0x45 : 0;
            tread[slot] = step * 8;
            hide_sprites();
            int first = used_sprites = scene == 3 ? 244 : 0;
            render_tanks();
            for (int i = first; i < used_sprites; i += 4) {
              auto data = OAM + i;
              if ((i - first) % 16 >= 8) {
                REQUIRE(data[0] == 255);
                continue;
              }
              putchar(data[3]);
              putchar(data[0]);
              putchar(data[2] & 63);
              for (int y = 0; y < 16; y++)
                for (int x = 0; x < 8; x++) {
                  int row = data[2] & 128 ? 15 - y : y;
                  int b = data[2] & 64 ? x : 7 - x;
                  auto tile = tiles[256 + 256 * (data[1] & 1) + (data[1] & 254) + row / 8];
                  putchar(((tile[row & 7] >> b) & 1) | (((tile[8 + (row & 7)] >> b) & 1) << 1));
                }
            }
          }
        }
}
constexpr int limit = 640;
struct Trace {
  u32 value[limit][4];
};
Trace isolated[28];
static void sound_test() {
  int slot, frames, count;
  unsigned reference;
  game_reset();
  while (scanf("%i,%d,%x,%d", &slot, &frames, &reference, &count) == 4) {
    REQUIRE(slot >= 0 && slot < 28 && frames < limit);
    audio_commands[slot] = 1;
    unsigned h = 2166136261u;
    int writes = 0;
    for (int f = 1; f <= frames; f++) {
      sequence(0);
      for (int j = 0; j < event_count; j++) {
        auto e = events[j];
        int channel = e.reg / 4, k = e.reg & 3;
        u8 parts[] = {u8(f), u8(f >> 8), u8(channel), u8(k), e.value};
        for (auto x : parts)
          h = (h ^ x) * 16777619;
        if (k == 3) {
          writes++;
          auto &out = isolated[slot].value[f][channel];
          for (int r = 0; r < 4; r++)
            out = (out << 8) | events[j - 3 + r].value;
        }
      }
    }
    REQUIRE(h == reference && writes == count);
    audio_clear = 1;
    sequence(0);
  }
  constexpr int mixes[][5] = {{16, 15, 17, -1, -1}, {15, 15, -1, -1, 10},  {16, 15, 17, -1, 10},
                              {3, -1, 19, -1, 20},  {108, 24, 25, 26, -1}, {36, 15, 17, -1, -1}};
  for (auto &mix : mixes) {
    bool pause = mix[0] == 36;
    game_reset();
    for (int i = 1; i <= 4; i++)
      if (mix[i] >= 0)
        audio_commands[mix[i]] = 1;
    if (mix[2] == 17 && mix[4] == 10)
      audio_commands[18] = 1;
    for (int f = 1; f <= mix[0]; f++) {
      if (pause && f == 6)
        audio_paused = audio_commands[0] = 1;
      if (pause && f == 16)
        audio_paused = 0;
      sequence(0);
      u32 actual[4] = {};
      for (int i = 0; i < event_count; i++)
        if ((events[i].reg & 3) == 3) {
          auto &v = actual[events[i].reg / 4];
          for (int r = 0; r < 4; r++)
            v = (v << 8) | events[i - 3 + r].value;
        }
      for (int c = 0; c < 4; c++) {
        if (pause && f == 16) {
          REQUIRE(!!actual[c] == (c < 2));
          continue;
        }
        bool frozen = pause && f >= 6 && f < 16;
        int id = frozen ? (c == 1 ? 0 : -1) : mix[c + 1], tick = frozen            ? f - 5
                                                                 : pause && f > 16 ? f - 10
                                                                                   : f;
        REQUIRE(actual[c] == (id < 0 ? 0 : isolated[id].value[tick][c]));
      }
    }
  }
}
static void state_test() {
  game_init(48000);
  REQUIRE(bytes > 0 && bytes <= sizeof scratch.data);
  for (int i = 0; i < 600; i++)
    game_step(i == 330 || i == 420 ? 8 : 0, 0);
  REQUIRE(mode == FIELD && players == 1);
  Snapshot saved;
  save(saved);
  u32 video[120], audio[120];
  for (int run = 0; run < 3; run++) {
    if (run == 2)
      game_init(48000);
    if (run)
      REQUIRE(game_load(saved.data, bytes));
    for (int f = 0; f < 120; f++) {
      game_step(16 | (f % 8 == 0), 0);
      u32 v = hash((const u8 *)game_framebuffer(f & 2), 256 * 240 * 4);
      u32 a = hash((const u8 *)game_audio_read(), game_audio_count() * sizeof(float));
      if (!run) {
        video[f] = v;
        audio[f] = a;
      } else
        REQUIRE(video[f] == v && audio[f] == a);
    }
  }
  REQUIRE(game_frame() == 720);
  REQUIRE(game_rewind() && game_frame() == 660);
  REQUIRE(!game_rewind());
  saved.data[22] ^= 1;
  REQUIRE(!game_load(saved.data, bytes) && game_frame() == 660);
  REQUIRE(!game_load(saved.data, bytes - 1));
  REQUIRE(game_load(game_save(), bytes));
  // The editor must not trigger the idle demonstration on returning to title.
  game_reset();
  for (int f = 0; f < 370; f++)
    game_step(f == 300 || f == 304 ? 4 : f == 309 ? 8 : 0, 0);
  REQUIRE(mode == EDIT && game_active() == 1);
  game_step(1, 0);
  game_step(0, 0);
  REQUIRE(board[0] == decode(0));
  game_step(8, 0);
  game_step(0, 0);
  for (int i = 0; i < 10; i++)
    game_step(0, 0);
  REQUIRE(custom && mode == TITLE && !demo);
  // Exit the idle demonstration and enter Construction with one pad.
  game_reset();
  for (int f = 0; f < 1100; f++)
    game_step(0, 0);
  REQUIRE(demo && players == 2 && !game_active());
  for (int f = 0; f < 125; f++)
    game_step(f == 0 || f == 95 ? 8 : f == 35 || f == 65 ? 4 : 0, 0);
  REQUIRE(mode == EDIT && game_active() == 1);
  save(saved);
  game_reset();
  REQUIRE(game_load(saved.data, bytes) && game_active() == 1);
  for (int f = 0; f < 130; f++)
    game_step(0, 0);
  REQUIRE(game_rewind() && game_active() == 1);
  game_reset();
  REQUIRE(!game_active());
  // Editor access after a two-player game must also require just one pad.
  for (int f = 0; f < 600; f++)
    game_step(f == 300 ? 4 : f == 330 || f == 420 ? 8 : 0, 0);
  REQUIRE(mode == FIELD && game_active() == 2);
  save(saved);
  title();
  for (int f = 0; f < 350; f++)
    game_step(f == 300 ? 4 : f == 310 ? 8 : 0, 0);
  REQUIRE(mode == EDIT && game_active() == 1);
  REQUIRE(game_load(saved.data, bytes) && game_active() == 2);
  // Verify the co-op bonus clears all seven columns on either side.
  for (int side = 0; side < 2; side++) {
    game_reset();
    players = 2;
    ending = STAGE_WON;
    tally_row = 5;
    totals[side] = 1;
    lives[side] = 1;
    award(side, 5);
    tally();
    REQUIRE(scores[side] == 1500);
    for (int i = 0; i < 7; i++)
      REQUIRE(dirty_tile[dirty_count - 7 + i] == "   1500"[i]);
  }
}
static void menu_test() {
  game_menu(Close, 0, 0);
  auto press = [](int k) { return game_menu(k, 1, 1); };
  press(Toggle);
  press(Choose);
  press(Choose);
  REQUIRE((menu_state() & 15) == Save);
  REQUIRE(press(Lock) == ToggleLock);
  press(Right);
  press(Choose);
  REQUIRE(press(Choose) == WriteCard);
  press(Close);
  for (int picture = 0; picture < 4; picture++) {
    press(Toggle);
    press(Down);
    press(Down);
    press(Choose);
    press(Choose);
    for (int i = 0; i < 7; i++) {
      REQUIRE(menu_layout(3, picture, 0, 15, 15)[0] < 512);
      press(Down);
    }
    press(Close);
  }
}
#include "ending.inc"
int main(int argc, char **argv) {
  if (argc == 2) {
    if (!strcmp(argv[1], "catalogue"))
      catalogue();
    else if (!strcmp(argv[1], "poses"))
      poses_test();
    else if (!strcmp(argv[1], "sound"))
      sound_test();
    else if (!strcmp(argv[1], "snapshots")) {
      game_init(48000);
      for (int i = 0; i <= 850; i++) {
        int one = i ? getchar() : 0, two = i ? getchar() : 0;
        game_step(one, two);
        if (i % 50 == 0)
          fwrite(game_save(), 1, game_save_size(), stdout);
      }
    } else
      ending_case(argv[1]);
    return 0;
  }
  state_test();
  menu_test();
}
