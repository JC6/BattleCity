#include "game.cpp"
#include "menu.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define REQUIRE(expr)                                                                              \
  do {                                                                                             \
    if (!(expr)) {                                                                                 \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr);                                   \
      exit(1);                                                                                     \
    }                                                                                              \
  } while (0)
static void catalogue() {
  fwrite(tiles, 1, sizeof tiles, stdout);
  fwrite(palettes, 1, sizeof palettes, stdout);
  fwrite(text_palette, 1, sizeof text_palette, stdout);
  for (int i = 0; i < 36; i++) {
    for (int k = 0; k < 169; k++)
      putchar((maps[i][k / 2] >> (4 * (k % 2))) & 15);
    if (i == 35) break;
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
            t.shield = has_trees && slot < 2 ? 1 : 0;
            board[70] = has_trees ? 0x45 : 0;
            tread[slot] = step * 8;
            hide_sprites();
            int first = used_sprites = scene == 3 ? 244 : 0;
            players = 2;
            shield_positions();
            render_tanks();
            // DFE9 and DA73 select independent columns and a four-tile tread.
            int facing[] = {0, 24, 16, 8};
            int tile = (slot == 2 ? 128 : 0) + grade * 32 + facing[dir] + 4 * step;
            int columns = has_trees && slot < 2 ? 4 : 2;
            REQUIRE(used_sprites == first + 4 * columns);
            for (int c = 0; c < columns; ++c) {
              const auto s = OAM + first + c * 4;
              REQUIRE(s[0] == t.y + 16 && s[3] == t.x + 16 + 8 * (c & 1));
              bool shield = columns == 4 && c < 2;
              REQUIRE(s[1] == (shield ? 0x29 : tile) + (c & 1) * 2);
              REQUIRE(s[2] == ((shield ? 2 : slot) | (has_trees ? 32 : 0)));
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
  for (int slot = 0; slot < 28; ++slot) {
    if (slot == UNUSED_SOUND)
      continue;
    game_reset();
    audio_commands[slot] = 1;
    for (int f = 1; f < limit; f++) {
      sequence(0);
      for (int j = 0; j < event_count; j++) {
        auto e = events[j];
        int channel = e.reg / 4, k = e.reg & 3;
        if (k == 3) {
          printf("%d,%d,%d", slot, f, channel);
          for (int r = 0; r < 4; r++)
            printf(",%d,%d", events[j - 3 + r].value, events[j - 3 + r].cycle);
          putchar('\n');
          auto &out = isolated[slot].value[f][channel];
          for (int r = 0; r < 4; r++)
            out = (out << 8) | events[j - 3 + r].value;
        }
      }
    }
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
static void editor_frame() {
  REQUIRE(mode == EDIT && game_active() == 1);
  REQUIRE(!memcmp(visible.colors, palettes, sizeof palettes));
  auto pixels = game_framebuffer(0);
  for (int y = 8; y < 232; ++y)
    for (int x = 224; x < 256; ++x)
      REQUIRE(pixels[y * 256 + x] == rgb[0]);
  // Both columns of the marker disappear together to reveal the painted cell.
  if (visible.sprites[0] == 255) {
    REQUIRE(visible.sprites[4] == 255);
    return;
  }
  for (int i = 0; i < 2; ++i) {
    auto s = visible.sprites + i * 4;
    REQUIRE(s[0] == 16 + cursor_y * 16 && s[3] == 16 + cursor_x * 16 + i * 8);
    REQUIRE(s[1] == 2 * i && s[2] == 0);
  }
}

static void tap(u8 button, int frames = 5) {
  game_step(button, 0);
  for (int i = 1; i < frames; ++i)
    game_step(0, 0);
}

static void custom_stage_test() {
  for (int count = 1; count <= 2; ++count) {
    game_reset();
    tap(0, 300);
    tap(4);
    tap(4);
    tap(8, 35);
    // Cover the entire 3x2 footprint and both possible player spawn points.
    for (int code = 0; code < 14; ++code) {
      for (int i = 0; i < 11; ++i)
        tap(32);
      for (int i = 0; i < 5; ++i)
        tap(128);
      for (int i = 0; i <= code; ++i)
        tap(1);
      tap(128 | 1);
      tap(128 | 1);
      tap(32 | 1);
      tap(128 | 1);
      for (int i = 0; i < 4; ++i)
        tap(64 | 1);
      Snapshot edited;
      save(edited);
      tap(8, 15);
      for (int i = 0; i < count; ++i)
        tap(4);
      tap(8, 45);
      REQUIRE(mode == CHOOSE_STAGE && players == count);
      // Two built-in maps have special terrain adjustments near the base.
      int selected = code == 10 ? 9 : code == 11 ? 20 : 0;
      for (int i = 0; i < selected; ++i)
        tap(1);
      tap(8, 92);
      REQUIRE(mode == FIELD);
      REQUIRE(stage == selected);
      constexpr int surround[] = {148, 149, 150, 161, 163};
      for (int index : surround) {
        REQUIRE(design[index] == decode(code));
        REQUIRE(board[index] == design[index]);
      }
      REQUIRE(board[162] == BASE * 16 + 15 && design[162] == decode(code));
      REQUIRE(board[160] == 0 && board[164] == (count == 2 ? 0 : decode(code)));
      for (int y = 22; y < 26; ++y)
        for (int x = 10; x < 16; ++x)
          REQUIRE(visible.table[66 + 32 * y + x] == field_tile(x, y));
      if (code == 10) {
        next_stage();
        tap(0, 125);
        REQUIRE(!editor_visits && stage == selected + 1 && mode == FIELD);
        REQUIRE(board[149] == (BRICK << 4 | 12));
      }
      REQUIRE(game_load(edited.data, bytes));
      tap(8, 15);
      tap(8, 35);
      REQUIRE(mode == EDIT && board[162] == decode(code));
    }
  }
}

static void controls_test() {
  game_reset();
  tap(0, 60);
  tap(32);
  REQUIRE(title_scroll);
  tap(4);
  REQUIRE(!title_scroll && selection == 0);
  tap(16);
  tap(32);
  REQUIRE(selection == 0);
  tap(4);
  tap(4);
  tap(8, 35);
  int shown = 0;
  for (int i = 0; i < 32; ++i) {
    game_step(0, 0);
    editor_frame();
    shown += visible.sprites[0] != 255;
  }
  REQUIRE(shown == 16);
  game_step(128 | 32, 0);
  for (int i = 1; i <= 25; ++i) {
    game_step(128 | 32, 0);
    REQUIRE(cursor_y == 0 && cursor_x == 1 + (i >= 20) + (i >= 25));
  }
  tap(0);
  tap(64 | 32);
  REQUIRE(cursor_x == 2 && cursor_y == 0);
  tap(32 | 16);
  REQUIRE(cursor_x == 2 && cursor_y == 1);
  tap(1 | 8, 15);
  REQUIRE(mode == TITLE && selection == 2 && design[15] == decode(0));
  tap(8, 35);
  REQUIRE(mode == EDIT && board[15] == decode(0));
  tap(0, 125);
  tap(1);
  REQUIRE(board[0] != 0 && game_rewind());
  REQUIRE(mode == EDIT && !board[0] && board[15] == decode(0));
}

static void shovel_test() {
  game_reset();
  editor_visits = players = 1;
  lives[0] = 3;
  memset(design, decode(10), sizeof design);
  start_stage();
  tap(0, 95);
  REQUIRE(mode == FIELD && terrain(80, 176) == WATER);
  spawned = 20;
  for (int i = 2; i < SLOTS; ++i)
    tanks[i].alive = 0;
  set_brick_parts(80, 176, 3);
  bonus = 6;
  collect_bonus(0);
  auto check = [](int material) {
    for (int y = 22; y < 26; ++y) {
      for (int x = 10; x < 16; ++x) {
        bool wall = (y == 23 && x >= 11 && x <= 14) || (y > 23 && (x == 11 || x == 14));
        int cell = wall ? material : int((y > 23 && x >= 12 && x <= 13) ? BASE : EMPTY);
        REQUIRE(terrain(8 * x, 8 * y) == cell);
        REQUIRE(visible.table[66 + 32 * y + x] == field_tile(x, y));
        REQUIRE(!missing_bricks[13 * y + x / 2]);
      }
    }
    REQUIRE(terrain(128, 176) == WATER && terrain(128, 192) == WATER);
    REQUIRE(visible.table[1011] == attribute(3, 6));
    REQUIRE(visible.table[1012] == attribute(4, 6));
    REQUIRE(design[148] == decode(10));
  };
  tap(0);
  check(STEEL);
  REQUIRE(wall_cell(88, 192, true, false) == STEEL);
  REQUIRE(fortify == 20);
  tap(0, 17 * 64 - (combat_frame & 63));
  REQUIRE(fortify == 3);
  tap(0);
  check(BRICK);
  tap(0, 16);
  check(STEEL);
  tap(0, 178);
  REQUIRE(!fortify);
  check(BRICK);
  REQUIRE(wall_cell(88, 192, true, false) == BRICK);
  base_state = 0;
  bonus = 6;
  collect_bonus(0);
  REQUIRE(!fortify && terrain(88, 192) == BRICK);
}

static void pause_test() {
  game_reset();
  tap(0, 300);
  tap(8, 45);
  tap(8, 160);
  REQUIRE(mode == FIELD && tanks[0].alive == ACTIVE);
  if (((ticks - 1 - clock_origin) & 3) == 2)
    game_step(0, 0);
  game_step(8 | 16 | 128, 0);
  u16 before = battle_ticks;
  game_step(0, 0);
  REQUIRE(mode == PAUSE && battle_ticks == before + 1 && tanks[0].dir == 1);
  REQUIRE(audio_paused && audio_commands[MUSIC_PAUSE]);
  tap(0, 35);
  game_step(8, 0);
  game_step(0, 0);
  REQUIRE(mode == FIELD && !audio_paused && battle_ticks == before + 1);
  game_step(0, 0);
  REQUIRE(battle_ticks == before + 2);
}

static void editor_test() {
  game_reset();
  tap(0, 300);
  auto begin = [&]() {
    tap(4);
    tap(4);
    tap(8, 35);
    editor_frame();
  };
  begin();
  for (int code = 0; code < 14; ++code) {
    tap(1);
    REQUIRE(board[0] == decode(code) && design[0] == board[0]);
    for (int q = 0; q < 4; ++q)
      REQUIRE(visible.table[66 + (q & 1) + 32 * (q >> 1)] == field_tile(q & 1, q >> 1));
    REQUIRE(visible.table[960] == attribute(0, 0));
    editor_frame();
  }
  tap(2);
  REQUIRE(board[0] == decode(12));
  // Hold the brush across the row, including a repeat against the boundary.
  for (int i = 0; i < 124; ++i)
    game_step(128 | 1, 0);
  tap(0);
  REQUIRE(cursor_x == 12 && cursor_y == 0);
  for (int i = 0; i < 13; ++i)
    REQUIRE(board[i] == decode(12));
  editor_frame();
  for (int i = 0; i < 13; ++i)
    tap(32);
  editor_frame();
  REQUIRE(cursor_x == 12 && cursor_y == 12);
  tap(1);
  REQUIRE(board[168] == decode(12));
  for (int i = 0; i < 6; ++i)
    tap(64);
  tap(1);
  REQUIRE(board[162] == decode(12));
  for (int i = 0; i < 7; ++i)
    tap(64);
  REQUIRE(cursor_x == 0 && cursor_y == 12);
  editor_frame();
  tap(8, 15);
  REQUIRE(mode == TITLE && selection == 2);
  tap(8, 35);
  editor_frame();
  REQUIRE(board[168] == decode(12) && board[162] == decode(12));
  tap(8, 35);
  tap(4);
  tap(8, 45);
  REQUIRE(mode == CHOOSE_STAGE);
  tap(8);
  REQUIRE(board[168] == decode(12) && board[162] == BASE * 16 + 15);
}

static void state_test() {
  game_init(48000);
  REQUIRE(bytes > 0 && bytes <= sizeof scratch.data && game_save()[2] == 3);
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
  Snapshot obsolete = saved;
  obsolete.data[2] = 2;
  u32 checksum = hash(obsolete.data, bytes - 4);
  Codec{obsolete.data, false, bytes - 4}.field(checksum);
  REQUIRE(!game_load(obsolete.data, bytes) && game_frame() == 660);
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
  REQUIRE(editor_visits && mode == TITLE && !demo);
  // Exit the idle demonstration and enter Construction with one pad.
  game_reset();
  for (int f = 0; f < 1100; f++)
    game_step(0, 0);
  REQUIRE(demo && players == 2 && !game_active());
  for (int f = 0; f < 125; f++)
    game_step(f == 0 || f == 95 ? 8 : f == 35 || f == 65 ? 4 : 0, 0);
  editor_frame();
  save(saved);
  game_reset();
  REQUIRE(game_load(saved.data, bytes) && game_active() == 1);
  editor_frame();
  for (int f = 0; f < 130; f++)
    game_step(0, 0);
  REQUIRE(game_rewind() && game_active() == 1);
  editor_frame();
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
}

static void combat_test() {
  // E395–E3A1 select enemies 4, 11 and 18 for bonus carriers in a twenty-enemy wave.
  for (int level = 0; level < 70; ++level) {
    game_reset();
    stage = level;
    players = 1;
    for (int n = 0; n < 20; ++n) {
      spawn_clock = dirty_count = 0;
      spawn_enemy();
      auto &enemy = tanks[5];
      REQUIRE(enemy.alive && spawned == n + 1);
      REQUIRE(enemy.carrier == (n == 3 || n == 10 || n == 17));
      REQUIRE(enemy.x == ((n + 1) % 3) * 96 && enemy.y == 0);
      if (level >= 35)
        REQUIRE(enemy.kind == ((enemies[34][n / 4] >> (2 * (n % 4))) & 3));
      enemy.alive = 0;
    }
  }
  // Each direction uses its own two-plane pattern. Fast shots move twice as far.
  for (int dir = 0; dir < 4; ++dir)
    for (int grade = 0; grade < 4; ++grade) {
      game_reset();
      auto &tank = tanks[0];
      tank.x = tank.y = 80;
      tank.dir = dir;
      tank.stars = grade;
      fire(0);
      advance_shots();
      constexpr int vx[] = {0, 1, 0, -1}, vy[] = {-1, 0, 1, 0};
      int offset = grade ? 12 : 10;
      REQUIRE(shots[0].x == 86 + vx[dir] * offset && shots[0].y == 86 + vy[dir] * offset);
      draw_shots();
      constexpr int bullet[] = {0xb1, 0xb7, 0xb5, 0xb3};
      REQUIRE(OAM[1] == bullet[dir] && OAM[2] == 2);
      fire(0);
      REQUIRE(shots[8].active == (grade >= 2));
    }
  game_reset();
  board[0] = decode(4);
  REQUIRE(wall_cell(0, 0, false, false) == BRICK && dirty_tile[0] == 12);
  REQUIRE(wall_cell(0, 0, false, false) == EMPTY);
  REQUIRE(wall_cell(0, 4, false, false) == BRICK && dirty_tile[1] == 0);
  board[0] = decode(9);
  REQUIRE(wall_cell(0, 0, false, false) == STEEL && terrain(0, 0) == STEEL);
  REQUIRE(wall_cell(0, 0, false, true) == BRICK && terrain(0, 0) == EMPTY);
  for (int type = 0; type < 6; ++type) {
    hide_sprites();
    bonus_code = type;
    draw_bonus();
    REQUIRE(OAM[1] == 0x81 + 4 * type && OAM[5] == OAM[1] + 2);
  }
}

static void menu_test() {
  game_menu(Close, 0, 0);
  auto press = [](int k) { return game_menu(k, 1, 1); };
  press(Toggle);
  press(Choose);
  press(Choose);
  REQUIRE((menu_state() & 15) == Save);
  for (int input = Keyboard; input <= Nintendo; ++input) {
    auto list = menu_layout(0, 0, 0, 1, 1, 16.f / 9, input);
    int count = int(list[0]);
    REQUIRE(count > 1 && count < 64);
    auto key = list + 1 + 9 * (count - 2);
    REQUIRE(key[0] == 3 && key[5] == 16 + input); // Delete, X, Y
    REQUIRE(key[9] == 3 && key[14] == 8);         // Unlock
  }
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
      auto list = menu_layout(3, picture, 0, 15, 15, 16.f / 9, Keyboard);
      int previews = 0, corners = 0;
      for (int j = 0; j < list[0]; j++) {
        auto item = list + 1 + 9 * j;
        if (item[0] == 6) {
          REQUIRE(item[3] > 0 && item[4] > 0);
          if (!previews)
            REQUIRE(item[3] == 256 && item[4] == 144);
          previews++;
        }
        if (item[0] == 1 && item[3] == 24 && item[4] == 24)
          corners++;
      }
      REQUIRE(previews == 5 && corners == 4);
      press(Down);
    }
    press(Close);
  }
}
#include "display.inc"
#include "ending.inc"
#include "battle.inc"
int main(int argc, char **argv) {
  if (argc == 2) {
    if (!strcmp(argv[1], "catalogue"))
      catalogue();
    else if (!strcmp(argv[1], "pages"))
      pages();
    else if (!strcmp(argv[1], "sound"))
      sound_test();
    else
      ending_case(argv[1]);
    return 0;
  }
  poses_test();
  combat_test();
  last_shot_test();
  base_test();
  battle_clock_test();
  pickup_test();
  battle_snapshot_test();
  demo_timing_test();
  display_test();
  curtain_test();
  title_return_test();
  scores_test();
  over_test();
  priority_test();
  layering_test();
  pause_visuals_test();
  secret_test();
  custom_stage_test();
  controls_test();
  shovel_test();
  pause_test();
  state_test();
  editor_test();
  menu_test();
  return 0;
}
