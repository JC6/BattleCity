#include "game.h"
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
#ifdef __wasm__
extern "C" void *memcpy(void *p, const void *src, __SIZE_TYPE__ n) {
  auto d = (u8 *)p;
  auto s = (const u8 *)src;
  while (n--)
    *d++ = *s++;
  return p;
}
extern "C" void *memset(void *p, int c, __SIZE_TYPE__ n) {
  auto d = (u8 *)p;
  while (n--)
    *d++ = c;
  return p;
}
#else
#include <string.h>
#endif

namespace {
#include "data.inc"
#define START 16
#define SELECT 32
#define FIRE 192
#define LIVE_SHOTS (SLOTS + 2)
#define SLOTS 8
#define GRENADE_BLAST_KIND 4 /* Explodes without a kill-score label. */
#define ACTIVE 1
#define SPAWNING 29 /* countdown to ACTIVE on eligible movement updates */
#define DYING 32
#define BLAST_START (DYING + 24) /* six 3-update phases, then 6 updates */
enum { TITLE, FIELD, EDIT, RESULT, OVER, PAUSE, CHOOSE_STAGE, GAME_OVER_PAGE, RECORD_PAGE };
enum { EMPTY, BRICK, STEEL, WATER, TREES, ICE, BASE };
enum {
  MUSIC_PAUSE,
  STAGE_PULSE1,
  STAGE_TRIANGLE,
  STAGE_PULSE2,
  LIFE_PULSE1,
  LIFE_PULSE2,
  PICKUP_SOUND,
  PLAYER_BLAST,
  UNUSED_SOUND,
  APPEAR_SOUND,
  ENEMY_BLAST,
  BASE_BLAST,
  BRICK_HIT,
  WALL_HIT,
  TANK_HIT,
  SHOT_SOUND,
  ICE_SOUND,
  PLAYER_MOTOR,
  ENEMY_MOTOR,
  COUNT_PULSE,
  COUNT_NOISE,
  RECORD_PULSE1,
  RECORD_PULSE2,
  RECORD_TRIANGLE,
  OVER_PULSE1,
  OVER_PULSE2,
  OVER_TRIANGLE,
  COOP_BONUS_SOUND
};
u8 audio_commands[28], audio_clear, audio_paused;
bool playing(int cue);
#define PLAY_CUE(id) (audio_commands[(id)] = 1)
#define STOP_CUE(id) (audio_commands[(id)] = 2)
typedef struct {
  u8 x, y, dir, alive, hp, kind;
  u8 decision;
  u8 stars, slide, stun, carrier;
  u16 shield;
} Tank;
typedef struct {
  u8 x, y, dir, active;
} Shot;
u8 pads[2], dirty_count, dirty_high[32], dirty_low[32], dirty_tile[32];
Tank tanks[SLOTS];
u8 tread[SLOTS], video_clock;
Shot shots[LIVE_SHOTS];
u8 board[169];
u8 design[169], lives[2], kills[2][4];
u8 press[2];
u32 scores[2], high_score;
u8 score_digits[2][7];
u8 high_digits[8];
u8 missing_bricks[26 * 13]; /* two 8px cells per byte, four bits per cell */
u16 freeze;
u16 fortify, battle_ticks;
u16 end_delay;
enum { STAGE_LIVE, STAGE_WON, STAGE_LOST };
u8 ending, ruined, tally_row, counted[2], totals[2], tally_frame;
static void game_over_page(void);
static void finish_loss_tally(void);
static void draw_game_over(void);
u8 rng, rng_index, combat_frame, clock_high;
u8 sprite_phase;
u8 clock_origin, demo, eliminated_timer, eliminated_side;
u8 title_scroll;
u8 actor_slot, contact_target, title_players, secret_keys;
u16 secret_frame;
u8 impact_slot, random_phase, target_x, target_y;
u8 last_drawn, draw_x, draw_y, draw_tile, draw_palette, pointer_row;
u8 end_sprite_x, end_sprite_y;
u8 field_low[8], field_high[8];
u8 next_x, next_y, probe_dx, probe_dy;
u8 collision_y, collision_x;
u8 shot_fast[LIVE_SHOTS], shot_blast[LIVE_SHOTS];
u8 sound_loops[3], probe_shot, empty_spawn_bytes, respawn_slot, tally_armor[2];
u8 has_trees, shell_probe_x, shell_probe_y, shield_sprites;
u8 group_left[4], group_index, player_flags[2];
u8 sound_source[2], sound_work[2], sound_channels;
u8 seen_active, seen_tanks;
u8 hud_row;
u8 seen_shots_lo, seen_shots_hi;
u16 field_ptr;
enum { MOVING, FIRING, DROPPING };
enum { ADVANCE, WAIT_ONE, WAIT_TWO, TURN, FOLLOW_P1, FOLLOW_P2, FOLLOW_BASE };
static const u8 slot_bits[] = {1, 2, 4, 8, 16, 32, 64, 128};
u8 mode, page_mode, selection, stage;
u8 players;
u8 spawned, defeated, spawn_clock;
u8 frame, used_sprites;
u8 cursor_x, cursor_y, brush, editor_visits;
u8 bonus_x, bonus_y, bonus, bonus_points;
u8 bonus_code, bonus_player;
u8 hud_dirty, editor_painted, repeat_delay, motor;
u32 next_life[2];
static const u8 masks[] = {10, 12, 5, 3, 15};
static const u8 palettes[] = {15, 23, 6, 0, 15, 60, 16, 18, 15, 41, 9, 11, 15, 0, 16, 32,
                              15, 24, 39, 56, 15, 10, 27, 59, 15, 12, 16, 32, 15, 4, 22, 32};
static const u8 text_palette[] = {15, 22, 22, 48, 15, 60, 16, 22, 15, 41, 9, 39, 15, 0, 16, 32};

enum Phase : u8 {
  Boot,
  Running,
  Closed,
  Transition,
  Loading,
  Reveal,
  ShowPage,
  LossDelay,
  DemoIntro,
  Credits
};
u8 phase, elapsed, delay, going_next, demo_wait, pending[2], held[2], input[2], OAM[256];
u32 ticks;
struct Picture {
  u8 table[1024], colors[32], sprites[256], scroll, blank;
};
Picture screen, visible, outgoing;
u16 address;
void ppu(u16 pos) { address = pos; }
void put(u8 value) {
  if (address >= 0x3f00)
    screen.colors[address & 31] = value;
  else
    screen.table[address & 1023] = value;
  ++address;
}
void hide_sprites() {
  for (int i = 0; i < 256; i += 4)
    OAM[i] = 255;
  used_sprites = 0;
}
void enter(Phase next, u8 duration = 0) {
  phase = next;
  elapsed = 0;
  delay = duration;
}
static void text(u8 x, u8 y, const char *s) {
  ppu(0x2000u + (u16)y * 32 + x);
  while (*s) {
    put(*s == '-' ? 0x6b : (u8)*s);
    ++s;
  }
}
static void number(u8 x, u8 y, u32 value, u8 digits) {
  char buffer[8];
  buffer[digits] = 0;
  while (digits) {
    buffer[--digits] = '0' + value % 10;
    value /= 10;
  }
  while (buffer[digits] == '0' && buffer[digits + 1])
    buffer[digits++] = ' ';
  text(x, y, buffer);
}
void clear_audio() {
  audio_clear = 1;
  audio_paused = motor = 0;
}
void begin_screen() {
  page_mode = mode;
  outgoing = screen;
  clear_audio();
  hide_sprites();
  memset(screen.table, 0, 1024);
  screen.blank = 1;
}
static void enqueue(u16 addr, u8 tile) {
  u8 i = dirty_count;
  if (i < 32) {
    dirty_high[i] = addr >> 8;
    dirty_low[i] = addr;
    dirty_tile[i] = tile;
    dirty_count = i + 1;
  }
}
u8 random8(void);
// DA93 starts at byte 4. The descending pass wraps through byte 0.
static int sprite_step() { return (frame ^ demo ^ sprite_phase) & 1 ? -4 : 4; }
static void sprite(u8 x, u8 y, u8 tile, u8 palette) {
  u8 i = used_sprites;
  if (i >= 252)
    return;
  if (mode == FIELD || mode == PAUSE)
    i = 4 + sprite_step() * (i / 4);
  OAM[i] = y + 16;
  OAM[i + 1] = tile;
  OAM[i + 2] = palette;
  OAM[i + 3] = x + 16;
  used_sprites += 4;
}
u8 terrain(u8 x, u8 y);

static void title_cursor(void) {
  u8 tile = 0x18 | (((frame - clock_origin) & 4) ? 0 : 4);
  hide_sprites();
  sprite(48, 115 + selection * 16, tile, 0);
  sprite(56, 115 + selection * 16, tile + 2, 0);
}
// D85E expands each set bit of the first pattern plane into a 4x4 brick.
static void brick_word(int x, int y, const char *word) {
  for (; *word; ++word, x += 32) {
    const auto glyph = tiles[256 + (u8)*word];
    for (int j = 0; j < 8; ++j) {
      int py = y + 4 + j * 4;
      for (int i = 0; i < 8; ++i) {
        int px = x + i * 4;
        if (glyph[j] & (128 >> i))
          screen.table[py / 8 * 32 + px / 8] |= 1 << ((py & 4) / 2 + (px & 4) / 4);
      }
    }
  }
}

// D1C8, CF30 and CF6E skip the millions digit. D951 uses all seven.
static void title_score(u8 end, u32 score) {
  if (score % 1000000)
    number(end - 6, 3, score, 6);
  else
    text(end - 2, 3, "00");
}
static void title(void) {
  if (demo)
    players = title_players;
  bool show_second = players == 2;
  begin_screen();
  title_scroll = demo ? 3 : 1;
  secret_keys = 0;
  sprite_phase = 0;
  demo = 0;
  page_mode = TITLE;
  counted[0] = 0x9c;
  counted[1] = 0x56;
  totals[0] = 255;
  totals[1] = 0;
  battle_ticks = 0;
  memcpy(screen.colors, text_palette, sizeof text_palette);
  brick_word(26, 46, "BATTLE");
  brick_word(60, 86, "CITY");
  title_score(10, scores[0]);
  title_score(20, high_score);
  text(2, 3, "\x5e-");
  text(11, 3, "HI-");
  if (show_second) {
    title_score(29, scores[1]);
    text(21, 3, "\x5f-");
  }
  text(11, 17, "1 PLAYER");
  text(11, 19, "2 PLAYERS");
  text(11, 21, "CONSTRUCTION");
  text(11, 23, "\x60\x61\x62\x63\x64\x65\x66\x67\x68");
  text(11, 25, "@1985 BNEI");
  enter(ShowPage, 7 + show_second + (show_second && scores[0] && scores[1]));
}
u8 block(u8 x, u8 y) { return (y >> 4) * 13 + (x >> 4); }
u8 quadrant(u8 x, u8 y) { return 1u << (((y & 8) >> 2) + ((x & 8) >> 3)); }
static void set_brick_parts(u8 x, u8 y, u8 remaining) {
  u8 *pair = &missing_bricks[(u16)(y >> 3) * 13 + (x >> 4)];
  u8 missing = 15 ^ remaining;
  if (x & 8)
    *pair = (*pair & 15) | (missing << 4);
  else
    *pair = (*pair & 240) | missing;
}
u8 decode(u8 code) {
  if (code < 5)
    return 16 + masks[code];
  if (code < 10)
    return 32 + masks[code - 5];
  if (code <= 12)
    return ((code - 7) << 4) | 15;
  return 0;
}
static const u8 tile_palette[] = {0, 0, 3, 1, 2, 3, 0};
static const u8 terrain_tiles[] = {0, 0x0f, 0x10, 0x12, 0x22, 0x21, 0xc8};
u8 attribute(u8 x, u8 y) {
  u8 v = 0, q, k, bx, by;
  for (q = 0; q < 4; q++) {
    bx = x * 2 + (q & 1);
    by = y * 2 + (q >> 1);
    k = 0;
    if (bx >= 1 && bx <= 13 && by >= 1 && by <= 13) {
      k = board[(by - 1) * 13 + bx - 1] >> 4;
      k = tile_palette[k];
    }
    v |= k << (q * 2);
  }
  return v;
}
static void place_base() {
  board[12 * 13 + 6] = BASE * 16 + 15;
}
static void fortress(u8 material) {
  u8 wall = material << 4;
  place_base();
  board[11 * 13 + 6] = wall + 12;
  board[11 * 13 + 5] = wall + 8;
  board[11 * 13 + 7] = wall + 4;
  board[12 * 13 + 5] = wall + 10;
  board[12 * 13 + 7] = wall + 5;
}
static void finish_map(void) {
  if (editor_visits) {
    // Construction restores the eagle alone. Its five neighbours belong to the player.
    place_base();
    return;
  }
  if (stage % 35 == 9 || stage % 35 == 20) {
    u8 x, y;
    for (x = 10; x <= 15; x += 5)
      for (y = stage % 35 == 9 ? 23 : 22; y <= (stage % 35 == 9 ? 25 : 23); y++)
        board[block(x * 8, y * 8)] &= ~quadrant(x * 8, y * 8);
  }
  if (stage % 35 == 20) {
    u8 x;
    for (x = 11; x <= 14; x++)
      board[block(x * 8, 176)] &= ~quadrant(x * 8, 176);
  }
  fortress(BRICK);
}
u8 field_tile(u8 x, u8 y) {
  u8 tile = terrain(x * 8, y * 8);
  return tile == BASE ? 0xc8 + 2 * (x & 1) + (y & 1) : terrain_tiles[tile];
}
/* HUD digits are drawn dark on the gray margin. */
static void hud_number(u8 row, u8 n) {
  u16 addr = 0x201du + (u16)row * 32;
  enqueue(addr, n < 10 ? (row == 25 ? 0x11 : 0x14) : 0x6e + n / 10);
  enqueue(addr + 1, 0x6e + n % 10);
}
static void editor_cursor() {
  // Two foreground columns, independent of the previous battle's foliage.
  hide_sprites();
  if (!((frame - clock_origin) & 16))
    return;
  sprite(cursor_x * 16, cursor_y * 16, 0, 0);
  sprite(cursor_x * 16 + 8, cursor_y * 16, 2, 0);
}
/* Each transfer replaces two complete nametable rows during vblank. */
static void close_curtain(void) {
  clear_audio();
  hide_sprites();
  // C159 switches from the title/score page back to the field nametable.
  if (going_next || editor_visits)
    memcpy(screen.table, outgoing.table, sizeof screen.table);
  else
    memset(screen.table, 0, sizeof screen.table);
  memcpy(screen.colors, palettes, sizeof palettes);
  for (int i = 0; i < 4; ++i)
    screen.colors[3 + i * 4] = 0;
  enter(Closed);
}
static void stage_label(void) {
  u8 i, n = stage + 1;
  for (i = 0; i < 5; ++i)
    enqueue(0x21cc + i, 0x23 + i);
  enqueue(0x21d2, n >= 10 ? 0x6e + n / 10 : 0x11);
  enqueue(0x21d3, 0x6e + n % 10);
}
static void arena_row(u8 *dest, u8 y) {
  memset(dest, 0x11, 32);
  if (y >= 2 && y < 28)
    for (u8 x = 0; x < 26; ++x)
      dest[x + 2] = field_tile(x, y - 2);
}
static void field_screen(void) {
  begin_screen();
  memcpy(screen.colors, palettes, sizeof palettes);
  for (u8 y = 0; y < 30; ++y)
    arena_row(screen.table + y * 32, y);
  for (u8 i = 0; i < 64; ++i)
    screen.table[960 + i] = attribute(i & 7, i >> 3);
  if (mode == EDIT)
    editor_cursor();
  enter(mode == EDIT ? ShowPage : DemoIntro, mode == EDIT ? 19 : 0);
}
static void clear_entry(u8 x, u8 y) {
  u8 index = block(x, y), q;
  u16 addr;
  /* The reference queues four tiles and an attribute even on clear ground.
     Account for that buffer space without uploading five unchanged tiles. */
  if (!board[index]) {
    empty_spawn_bytes += 20;
    return;
  }
  board[index] = 0;
  addr = 0x2042u + (u16)(y >> 3) * 32 + (x >> 3);
  for (q = 0; q < 4; ++q) {
    set_brick_parts(x + 8 * (q & 1), y + 8 * (q >> 1), 15);
    enqueue(addr + (q & 1) + 32 * (q >> 1), 0);
  }
  enqueue(0x23c0u + (u16)((y + 16) >> 5) * 8 + ((x + 16) >> 5),
          attribute((x + 16) >> 5, (y + 16) >> 5));
}
static void reset_tank(u8 i, u8 kind, u8 x, u8 y) {
  Tank *t = &tanks[i];
  t->x = x;
  t->y = y;
  t->dir = i < 2 ? 0 : 2;
  t->kind = kind;
  t->alive = SPAWNING;
  seen_tanks |= slot_bits[i];
  if (i < 2)
    respawn_slot = i + 1;
  clear_entry(x, y);
  t->hp = kind == 3 ? 4 : 1;
  t->decision = ADVANCE;
  t->shield = 0;
  t->stars = t->stun = t->carrier = 0;
}
static void start_stage(void) {
  u8 i;
  const u8 *map = maps[demo ? 35 : stage % 35];
  if (!demo) {
    PLAY_CUE(STAGE_PULSE1);
    PLAY_CUE(STAGE_TRIANGLE);
    PLAY_CUE(STAGE_PULSE2);
  }
  if (editor_visits && !demo) {
    memcpy(board, design, sizeof board);
  } else {
    for (int cell = 0; cell < 169; ++cell)
      board[cell] = decode((map[cell / 2] >> (cell % 2 * 4)) & 15);
  }
  finish_map();
  has_trees = 0;
  for (i = 0; i < 169; ++i)
    if ((board[i] >> 4) == TREES) {
      has_trees = 1;
      break;
    }
  memcpy(group_left, enemy_groups[stage < 35 && !demo ? stage : 34], sizeof(group_left));
  group_index = 0;
  ending = ruined = eliminated_timer = 0;
  spawned = defeated = 0;
  memset(shot_blast, 0, sizeof(shot_blast));
  spawn_clock = 0;
  /* Ice momentum survives a lost life and resets between stages. */
  tanks[0].slide = tanks[1].slide = 0;
  bonus_x = bonus = bonus_points = 0;
  freeze = fortify = battle_ticks = 0;
  {
    memset(missing_bricks, 0, sizeof(missing_bricks));
    for (i = 0; i < 4; i++)
      kills[0][i] = kills[1][i] = 0;
  }
  for (i = 0; i < SLOTS; i++)
    tanks[i].alive = 0;
  for (i = 0; i < LIVE_SHOTS; i++)
    shots[i].active = 0;
  if (demo)
    field_screen();
  else
    enter(Loading, editor_visits ? 0 : 13);
}
static void spawn_players() {
  u8 i, stars;
  for (i = 0; i < 4; ++i)
    enqueue(0x3f03 + i * 4, palettes[3 + i * 4]);
  for (i = 0; i < players; i++)
    if (lives[i]) {
      stars = tanks[i].stars;
      reset_tank(i, 0, i ? 128 : 64, 192);
      tanks[i].stars = stars;
    }
}
// C377, C37D and C859 separate the three writes by one vblank each.
static void open_panel(int step) {
  if (step == 0) {
    for (int y = 3; y <= 12; ++y)
      memset(screen.table + y * 32 + 29, 0x6a, 2);
  } else if (step == 1) {
    memcpy(screen.table + 17 * 32 + 29, "\x58\x13", 2);
    if (players == 2)
      memcpy(screen.table + 20 * 32 + 29, "\x5a\x13", 2);
    for (u8 i = 0; i < 2; ++i) {
      enqueue(0x22fdu + i * 32, 0x6c + i);
      enqueue(0x22feu + i * 32, 0xfc + i);
    }
    hud_row = players == 2 ? 21 : 18;
    hud_number(25, stage + 1);
    hud_dirty = 1;
  }
}
static void ready() {
  if (demo) {
    /* The original resets its counter while preparing the demo nametable. */
    clock_origin = video_clock - 17;
    audio_paused = 1;
    sound_work[1] = 0;
    counted[1] = 0x78;
    next_life[0] = next_life[1] = 20000ul;
  }
  combat_frame = video_clock - clock_origin;
  /* The high counter is cleared at player spawn, two vblanks before the HUD is ready. */
  clock_high = (combat_frame & 63) < 2;
  PLAY_CUE(ENEMY_MOTOR);
  mode = FIELD;
  enter(Running);
}
static void award(u8 player, u8 hundreds);

static void next_stage(void) {
  /* Three display frames during the map transition have NMI disabled. */
  sprite_phase ^= 1;
  editor_visits = 0;
  stage = (stage + 1) % 70;
  enter(Transition);
}
#define SCORE_COLUMN(p) ((p) ? 23 : 5)
static void result(void) {
  u8 p, k, q, start = video_clock;
  /* The reference suspends the game clock while drawing the score page. */
  clock_origin += 3;
  begin_screen();
  page_mode = ending == STAGE_WON ? RESULT : OVER;
  memcpy(screen.colors, text_palette, sizeof text_palette);
  // D0D9 selects the red headings, coloured scores and both bonus labels.
  for (int side = 0; side <= 5; side += 5) {
    memset(screen.table + 0x3c8 + side, 0x50, 3);
    memset(screen.table + 0x3d0 + side, 0x0a, 3);
    memset(screen.table + 0x3f0 + side, 0x05, 3);
  }
  memset(screen.table + 0x3c0, 0x50, 4);
  memset(screen.table + 0x3c4, 0xa0, 4);
  text(8, 3, "HI-SCORE");
  /* Keep the last digit at column 23. */
  number(18, 3, high_score, 6);
  text(12, 5, "STAGE");
  number(18, 5, stage + 1, 2);
  text(6, 23, "TOTAL");
  ppu(0x22cc);
  for (q = 0; q < 8; ++q)
    put(0x5c);
  for (p = 0; p < players; ++p) {
    text(p ? 21 : 3, 7, p ? "\x5f-PLAYER" : "\x5e-PLAYER");
    number(SCORE_COLUMN(p), 9, scores[p], 6);
    totals[p] = counted[p] = 0;
    for (k = 0; k < 4; ++k) {
      text(p ? 26 : 8, 12 + k * 3, "PTS");
      text(p ? 17 : 14, 12 + k * 3, p ? "\x5d" : "\x5b");
      totals[p] += kills[p][k];
    }
  }
  for (k = 0; k < 4; ++k)
    for (q = 0; q < 2; ++q)
      sprite(105 + q * 8, 76 + k * 24, 0x80 + k * 32 + q * 2, 2);
  enter(ShowPage, players == 2 ? 10 : 8);
  tally_row = 0;
  tally_frame = start + (players == 2 ? 42 : 40);
}
static void queue_digits(u16 end, u16 n) {
  do {
    enqueue(end--, '0' + n % 10);
    n /= 10;
  } while (n);
}
// Clear all six visible columns when the bonus carries into the millions.
static void refresh_score(u8 p) {
  u8 n, blank = 1, tile;
  u8 column = 0x20 + SCORE_COLUMN(p);
  const u8 *digits = score_digits[p];
  for (n = 1; n < 7; ++n) {
    tile = digits[n];
    if (tile || n == 6)
      blank = 0;
    enqueue(0x2100u | column++, blank ? ' ' : '0' + tile);
  }
}
static void tally(void) {
  u8 p, n, active = 0;
  u16 row;
  if ((signed char)(frame - tally_frame) < 0)
    return;
  if (tally_row < 4) {
    row = 0x2180u + (u16)tally_row * 96;
    for (p = 0; p < players; ++p) {
      n = counted[p];
      if (n < kills[p][tally_row]) {
        ++n;
        counted[p] = n;
        active = 1;
      }
      queue_digits(row + (p ? 19 : 13), n);
      queue_digits(row + (p ? 24 : 6), (u16)n * (tally_row + 1) * 100);
    }
    if (active) {
      PLAY_CUE(COUNT_PULSE);
      PLAY_CUE(COUNT_NOISE);
      tally_frame += 9;
    } else {
      if (tally_row < 3)
        counted[0] = counted[1] = 0;
      ++tally_row;
      tally_frame += tally_row == 4 ? 38 : 30;
    }
  } else if (tally_row == 4) {
    /* The final row's two point totals remain in the decimal score buffers. */
    tally_armor[0] = counted[0] + 1;
    tally_armor[1] = counted[1] + 1;
    for (p = 0; p < players; ++p)
      queue_digits(0x22e0u + (p ? 19 : 13), totals[p]);
    ++tally_row;
    tally_frame += 15;
  } else if (tally_row == 5) {
    if (ending == STAGE_WON && players == 2 && totals[0] != totals[1]) {
      p = totals[1] > totals[0];
      if (lives[p]) {
        PLAY_CUE(COOP_BONUS_SOUND);
        award(p, 10);
        queue_digits(0x2340u + (p ? 25 : 6), 1000);
        row = 0x2320u + (p ? 22 : 3);
        for (n = 0; n < 6; ++n)
          enqueue(row + n, "BONUS\x15"[n]);
        for (n = 0; n < 3; ++n)
          enqueue(0x2340u + (p ? 27 : 8) + n, "PTS"[n]);
        refresh_score(p);
      }
    }
    ++tally_row;
    tally_frame += 120;
  } else if (ending == STAGE_WON)
    next_stage();
  else
    finish_loss_tally();
}
/* Keep the three-frame loss delay outside the timing-sensitive tally. */
static void finish_loss_tally(void) { enter(LossDelay); }
static void game_over_page(void) {
  editor_visits = 0;
  draw_game_over();
}
static void draw_game_over(void) {
  begin_screen();
  page_mode = GAME_OVER_PAGE;
  memcpy(screen.colors, palettes, sizeof palettes);
  brick_word(60, 70, "GAME");
  brick_word(60, 120, "OVER");
  enter(ShowPage, 5);
}
static void finish_game(void) {
  u32 best = scores[0] > scores[1] ? scores[0] : scores[1];
  u8 i = 0;
  if (best <= high_score) {
    title();
    return;
  }
  high_score = best;
  memcpy(high_digits, score_digits[scores[1] > scores[0]], 7);
  begin_screen();
  page_mode = RECORD_PAGE;
  ppu(0x3f01);
  put(15);
  put(6);
  put(0);
  brick_word(16, 50, "HISCORE");
  /* A new record is positive. Draw its significant digits from the cache,
     keeping the units digit at column 26. */
  while (!high_digits[i])
    ++i;
  for (; i < 7; ++i) {
    char digit[] = {char('0' + high_digits[i]), 0};
    brick_word(16 + i * 32, 100, digit);
  }
  enter(ShowPage, 6);
}
void snapshot_occupancy(void);
u8 move_tank(u8 i, u8 direction);
void fire(u8 i);
u8 spawn_interval(void) {
  return 190 - 4 * (stage < 35 ? stage + 1 : 35) -
         (players == 2 && (!demo || selection == 1) ? 20 : 0);
}
#include "combat-random.inc"

static void spawn_enemy(void) {
  static const u8 entries[] = {96, 192, 0};
  u8 i, x, limit = players == 2 && !demo ? 7 : 5;
  if (spawn_clock) {
    --spawn_clock;
    return;
  }
  if (spawned >= 20)
    return;
  for (i = limit; i >= 2 && tanks[i].alive; --i) {
  }
  if (i < 2)
    return;
  x = entries[spawned % 3];
  reset_tank(i,
             (enemies[stage < 35 && !demo ? stage : 34][spawned >> 2] >> (2 * (spawned & 3))) & 3,
             x, 0);
  tanks[i].carrier = (spawned == 3 || spawned == 10 || spawned == 17);
  if (tanks[i].carrier)
    bonus_x = bonus = 0;
  spawned++;
  enqueue(0x207du + (u16)((20 - spawned) >> 1) * 32 + ((20 - spawned) & 1), 0x11);
  spawn_clock = spawn_interval();
}
static void award(u8 player, u8 hundreds) {
  static const u16 points[] = {0, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000};
  u8 digit = 4, carry = hundreds;
  /* Every award is a multiple of 100. Keep the seven score digits available
     to the random mixer without a 32-bit division in the battle loop. */
  if (demo)
    return;
  while (carry) {
    u8 n = score_digits[player][digit] + carry;
    carry = n >= 10;
    score_digits[player][digit] = carry ? n - 10 : n;
    if (!digit)
      break;
    --digit;
  }
  scores[player] += points[hundreds];
  if (next_life[player] && scores[player] >= next_life[player]) {
    PLAY_CUE(LIFE_PULSE1);
    PLAY_CUE(LIFE_PULSE2);
    next_life[player] = 0;
    ++lives[player];
    hud_dirty = 1;
  }
  if (scores[player] >= 10000000ul)
    scores[player] -= 10000000ul;
}
static void score_enemy(u8 target, u8 owner) {
  Tank *t = &tanks[target];
  PLAY_CUE(ENEMY_BLAST);
  t->alive = BLAST_START;
  t->decision = 1;
  ++kills[owner][t->kind];
  award(owner, t->kind + 1);
}
u8 near_bonus(const Tank *t) {
  return t->alive == ACTIVE && (u8)(t->x - bonus_x + 11) < 23 && (u8)(t->y - bonus_y + 11) < 23;
}
u8 bonus_picker(void) {
  if (near_bonus(&tanks[1]))
    return 1;
  if (near_bonus(&tanks[0]))
    return 0;
  return 255;
}
static void drop_bonus(void) {
  static const u8 kinds[] = {2, 3, 6, 1, 5, 4, 5, 1};
  static const u8 codes[] = {0, 3, 0, 1, 5, 4, 2};
  if (probe_shot < LIVE_SHOTS) {
    Shot *s = &shots[probe_shot];
    u8 x = s->x + 17 + (s->dir & 1), y = s->y + 18 - (s->dir & 1);
    field_ptr = 0x400u + ((u16)(y & 248) << 2) + (x >> 3);
  }
  random_phase = DROPPING;
  do {
    pointer_row = random8() & 3;
    bonus_x = 24 + pointer_row * 48;
    pointer_row = random8() & 3;
    bonus_y = 24 + pointer_row * 48;
    bonus_code = 255;
    bonus_player = bonus_picker();
    bonus_points = bonus_player < 2 ? 50 : 0;
  } while (bonus_points);
  bonus = kinds[random8() & 7];
  bonus_code = codes[bonus];
  PLAY_CUE(APPEAR_SOUND);
}
static void hit_tank(u8 i, u8 owner) {
  Tank *t = &tanks[i];
  if (t->shield)
    return;
  if (i >= 2) {
    if (t->carrier) {
      actor_slot = i;
      drop_bonus();
      if (t->kind == 3)
        t->carrier = 0;
    }
    if (--t->hp == 0)
      score_enemy(i, owner);
    else
      PLAY_CUE(TANK_HIT);
    return;
  }
  t->alive = BLAST_START;
  t->stars = 0;
  PLAY_CUE(PLAYER_BLAST);
}
void advance_shots(void);
u8 shell_impact(u8 index);
void resolve_shots(void);
void projectile(u8 index) {
  Shot *s;
  u8 hit, j;
  s = &shots[index];
  if (shot_fast[index] || ((index ^ combat_frame) & 1)) {
    collision_y = (s->dir & 1) ? 4 : 0;
    collision_x = 4 - collision_y;
    hit = shell_impact(index);
    if (hit) {
      s->active = 0;
      shot_blast[index] = 9;
      if (hit == BASE) {
        if (!ruined) {
          ruined = 1;
          ending = STAGE_LOST;
          end_delay = 295;
          for (j = 0; j < 4; ++j)
            enqueue(0x234eu + (j & 1) + (j >> 1) * 32, 0xcc + (j & 1) * 2 + (j >> 1));
          PLAY_CUE(BASE_BLAST);
          PLAY_CUE(PLAYER_BLAST);
        }
      }
      return;
    }
  }
}

/* The collision scan visits tanks in hardware slot order. A newly stunned or
   destroyed tank ends its scan, while armour and shields can take more hits. */

u8 strike_tank(u8 index) {
  u8 owner = index & 7;
  Tank *t = &tanks[contact_target];
  shots[index].active = 0;
  if (t->shield)
    return 0;
  shot_blast[index] = 9;
  if (contact_target < 2 && owner < 2) {
    if (demo || t->stun)
      return 0;
    t->stun = 200;
    return 1;
  }
  impact_slot = index;
  hit_tank(contact_target, owner);
  return t->alive != ACTIVE;
}
static void set_walls(u8 material) {
  // The shovel replaces the entire 3x2 footprint, including any custom
  // terrain outside the eight wall tiles. Keep the two cells to its right.
  fortress(material);
  for (u8 y = 22; y < 26; ++y) {
    memset(missing_bricks + y * 13 + 5, 0, 3);
    for (u8 x = 10; x < 16; ++x) {
      u16 addr = 0x2042 + y * 32 + x;
      u8 tile = terrain(x * 8, y * 8);
      if (tile == material || (!tile && screen.table[addr & 1023]))
        enqueue(addr, terrain_tiles[tile]);
    }
  }
  enqueue(0x23f3, attribute(3, 6));
  enqueue(0x23f4, attribute(4, 6));
}
void drive_player(u8 i) {
  Tank *t = &tanks[i];
  if ((combat_frame & 3) == 2)
    return;
  if ((player_flags[i] & 0xf0) == 0xa0) {
    move_tank(i, t->dir);
  } else if (t->slide > 128) {
    --t->slide;
    tread[i] ^= 8;
    move_tank(i, t->dir);
  } else {
    player_flags[i] -= 4;
    if (!(player_flags[i] & 12)) {
      player_flags[i] = (player_flags[i] & 3) | 0xa0;
      pointer_row = 0xa0;
    }
  }
}
static void collect_bonus(u8 i) {
  u8 j;
  if (bonus == 1) {
    if (tanks[i].stars < 3)
      ++tanks[i].stars;
  }
  if (bonus == 2)
    tanks[i].shield = 640 - (combat_frame & 63);
  if (bonus == 3)
    freeze = 640 - (combat_frame & 63);
  if (bonus == 4) {
    PLAY_CUE(LIFE_PULSE1);
    PLAY_CUE(LIFE_PULSE2);
    ++lives[i];
    hud_dirty = 1;
  }
  if (bonus == 5) {
    PLAY_CUE(ENEMY_BLAST);
    for (j = 2; j < SLOTS; j++)
      if (tanks[j].alive == ACTIVE) {
        tanks[j].alive = BLAST_START;
        tanks[j].decision = 0;
        tanks[j].kind = GRENADE_BLAST_KIND;
        tanks[j].carrier = 0;
      }
    hud_dirty = 1;
  }
  if (bonus == 6 && !ending && !ruined) {
    fortify = 1280 - (combat_frame & 63);
    set_walls(STEEL);
  }
  bonus = 0;
  bonus_points = 50;
  award(i, 5);
  if (!demo)
    PLAY_CUE(PICKUP_SOUND);
}
/* Enemy decisions consume movement updates, separate from the firing roll. */
static void request_direction(u8 i) {
  Tank *t = &tanks[i];
  u8 clock = clock_high, interval = spawn_interval();
  if (clock <= (interval >> 3)) {
    t->dir = -random8() & 3;
    t->decision = ADVANCE;
  } else if (clock > (interval >> 2)) {
    t->decision = FOLLOW_BASE;
    pointer_row = 0xb0;
  } else {
    t->decision = (!tanks[0].alive || ((i & 1) && tanks[1].alive)) ? FOLLOW_P2 : FOLLOW_P1;
    pointer_row = t->decision == FOLLOW_P2 ? 0xc0 : 0xd0;
  }
}
static void face_target(Tank *t, u8 action) {
  u8 x = 96, y = 192, horizontal;
  if (action != FOLLOW_BASE) {
    Tank *target = &tanks[action - FOLLOW_P1];
    x = target->x;
    y = target->y;
  }
  target_x = x + 24;
  target_y = y + 24;
  collision_x = y > t->y ? 2 : y == t->y;
  collision_y = 3 * collision_x + (x > t->x ? 2 : x == t->x);
  horizontal = random8() & 1;
  if (x != t->x && (horizontal || y == t->y))
    t->dir = x < t->x ? 3 : 1;
  else
    t->dir = y > t->y ? 2 : 0;
}
void enemy(u8 i) {
  Tank *t = &tanks[i];
  u8 aligned, action = t->decision;
  if (action) {
    /* The two dispatch-address bytes are also inputs to the random mixer. */
    static const u16 handler[] = {0xdc7c, 0xdc52, 0xdc52, 0xdd48, 0xdd7e, 0xdd89, 0xdd94};
    field_ptr = handler[action];
    if (action <= WAIT_TWO) {
      if (!--t->decision)
        pointer_row = 0xa0;
      return;
    }
    if (action != TURN) {
      face_target(t, action);
      t->decision = ADVANCE;
    } else if (random8() & 1) {
      t->dir = (t->dir + ((random8() & 1) ? 3 : 1)) & 3;
      t->decision = ADVANCE;
    } else
      request_direction(i);
    return;
  }
  field_ptr = 0xdc7c;
  aligned = ((t->x | t->y) & 7) == 0;
  if (aligned && !(random8() & 15)) {
    request_direction(i);
    return;
  }
  if (!move_tank(i, t->dir)) {
    if (random8() & 3) {
      tread[i] ^= 8;
      t->decision = WAIT_TWO;
      pointer_row = 0x80;
    } else {
      t->dir ^= 2;
      if (aligned) {
        t->decision = TURN;
        pointer_row = 0x90;
      }
    }
  }
}
void draw_shots(void);
void remember_end_shots(void);
void draw_bonus(void);
void render_tanks(void);
void shoot_players(void);
void enemy_fire_rolls(void);
void shield_positions(void);
/* Message sprites leave the underlying field intact. */
void notice(u8 first, u8 n, u8 x, u8 y);
void move_actors(void);
/* The original decrements these timers when its low clock wraps 64.
   Restarting the clock starts a full interval for every remaining unit. */
static void restart_battle_clock(void) {
  tanks[0].shield = (tanks[0].shield + 63) & 0xffc0;
  tanks[1].shield = (tanks[1].shield + 63) & 0xffc0;
  fortify = (fortify + 63) & 0xffc0;
  freeze = (freeze + 63) & 0xffc0;
  clock_origin = frame;
  combat_frame = 0;
}
void advance_effect(u8 i) {
  Tank *t = &tanks[i];
  if (t->alive >= DYING) {
    u8 advance =
        i < 2 ? (combat_frame & 3) != 2 : ((combat_frame ^ i) & 1) || (t->kind == 1 && t->decision);
    if (advance && --t->alive == DYING) {
      t->alive = 0;
      if (i >= 2)
        ++defeated;
      else {
        --lives[i];
        hud_dirty = 1;
        if (lives[i])
          reset_tank(i, 0, i ? 128 : 64, 192);
        if (!lives[i] && players == 2 && lives[i ^ 1] && !ending) {
          restart_battle_clock();
          eliminated_timer = 208;
          eliminated_side = i;
        }
        if (!ending && !lives[0] && (players == 1 || !lives[1])) {
          ending = STAGE_LOST;
          end_delay = 256;
        }
      }
    }
    return;
  }
  if (t->alive > ACTIVE) {
    if ((i < 2 ? (combat_frame & 3) != 2 : ((combat_frame ^ i) & 1)) && --t->alive == ACTIVE) {
      tread[i] = 0;
      seen_active |= slot_bits[i];
      if (i < 2) {
        /* The helmet pass follows the spawn pass, including on a 64-tick boundary. */
        t->shield = 191 - ((combat_frame - 1) & 63);
        player_flags[i] = 0xa0;
      } else {
        while (group_index < 3 && !group_left[group_index])
          ++group_index;
        if (group_left[group_index])
          --group_left[group_index];
      }
    }
    return;
  }
}

// The controller resolves simultaneous directions right, left, down, then up.
// Direction numbers here run counterclockwise from up.
static u8 pad_direction(u8 pad) {
  return (pad & 1) ? 3 : (pad & 2) ? 1 : (pad & 4) ? 2 : 0;
}

// E23B, E0D8 and DEA6 still run on pause. Shields belong to the
// movement pass. During the demo and stage ending, bullets are drawn last.
static void draw_actors(u8 clock) {
  if (bonus_x && bonus_points && !--bonus_points)
    bonus_x = 0;
  if (bonus_x && (bonus_points || (bonus && (clock & 8))))
    draw_bonus();
  bool last = demo || (ending && end_delay <= 256);
  if (!last)
    draw_shots();
  render_tanks();
  if (last) {
    draw_shots();
    remember_end_shots();
  }
}
static void play(void) {
  u8 i;
  if ((u8)(frame - clock_origin) % 64 < (combat_frame & 63))
    ++clock_high;
  combat_frame = frame - clock_origin;
  if (demo) {
    if (press[0] & (START | SELECT)) {
      title();
      title_scroll = 0;
      title_cursor();
      battle_ticks = 640 - ((frame - clock_origin) & 63);
      return;
    }
    for (i = 2; i--;) {
      u8 slot = i + 2, direction;
      Tank *p = &tanks[i], *target;
      if (tanks[slot].alive != ACTIVE)
        slot += 2;
      if (tanks[slot].alive != ACTIVE)
        --slot;
      target = &tanks[slot];
      if (target->alive == ACTIVE || bonus) {
        u8 x = bonus ? bonus_x : target->x, y = bonus ? bonus_y : target->y;
        collision_x = y > p->y ? 2 : y == p->y;
        collision_y = 3 * collision_x + (x > p->x ? 2 : x == p->x);
        if (x != p->x && (((clock_high >> 1) ^ i) & 1 || y == p->y))
          direction = x > p->x ? 1 : 2;
        else
          direction = y > p->y ? 4 : 8;
        target_x = x + 24;
        target_y = y + 24;
        pads[i] = direction | FIRE;
        press[i] = p->y < 176 ? pads[i] : direction;
      } else
        pads[i] = press[i] = 0;
    }
  }
  if (ending && end_delay)
    --end_delay;
  if (ruined && end_delay < 256) {
    pads[0] = pads[1] = press[0] = press[1] = 0;
  }
  ++battle_ticks;
  if (freeze)
    --freeze;
  if (fortify && !ruined && --fortify <= 192 && (!fortify || !(combat_frame & 15)))
    set_walls((fortify && (combat_frame & 16)) ? STEEL : BRICK);
  respawn_slot = 0;
  snapshot_occupancy();
  if ((combat_frame & 3) != 2) {
    for (i = players; i--;) {
      if (tanks[i].alive == ACTIVE) {
        u8 p = pads[i];
        Tank *t = &tanks[i];
        /* Ice is sampled at the tank centre before the direction is read.
           The high bit marks ice, the low bits count movement updates. */
        t->slide &= 0x7f;
        if (terrain(t->x + 8, t->y + 8) == ICE)
          t->slide |= 0x80;
        if ((p & 15) && !t->stun && (t->slide & 0x90) != 0x90) {
          if (t->slide == 0x80) {
            t->slide = 0x9c;
            PLAY_CUE(ICE_SOUND);
          }
          pointer_row = pad_direction(p);
          player_flags[i] = 0xa0 | pointer_row;
          if ((pointer_row ^ tanks[i].dir) & 1) {
            t->x = (t->x + 4) & 248;
            t->y = (t->y + 4) & 248;
          }
          tanks[i].dir = (-pointer_row) & 3;
        } else {
          /* The input pass counts down friendly fire before enemies choose their direction. */
          if (t->stun)
            --t->stun;
          player_flags[i] = (player_flags[i] & 15) | 0x88;
          pointer_row = 0x80;
        }
      }
    }
  }
  random_phase = MOVING;
  move_actors();
  field_ptr = shots[0].active ? 0xe051 : shot_blast[0] ? 0xe076 : 0xdbf0;
  advance_shots();
  shoot_players();
  random_phase = FIRING;
  hide_sprites();
  shield_positions();
  if (!freeze)
    enemy_fire_rolls();
  spawn_enemy();
  resolve_shots();
  if (bonus && (bonus_player = bonus_picker()) < 2) {
    /* A pickup returns from the combat pass before the motor sound handler. */
    collect_bonus(bonus_player);
  } else {
    i = ((pads[0] & 15) && tanks[0].alive) || (players == 2 && (pads[1] & 15) && tanks[1].alive);
    if (motor != i) {
      if (i)
        PLAY_CUE(PLAYER_MOTOR);
      else
        STOP_CUE(PLAYER_MOTOR);
      motor = i;
    }
  }
  if (mode != FIELD)
    return;
  if (!ending && defeated == 20) {
    ending = STAGE_WON;
    end_delay = 128;
  }
  if (hud_dirty) {
    hud_number(18, lives[0] ? lives[0] - 1 : 0);
    if (players == 2)
      hud_number(21, lives[1] ? lives[1] - 1 : 0);
    hud_dirty = 0;
  }
  if (eliminated_timer && !ending) {
    u8 distance = 208 - eliminated_timer;
    if (distance > 48)
      distance = 48;
    i = eliminated_side ? 168 - distance : 8 + distance;
    notice(0x79, 4, i, 192);
    --eliminated_timer;
  }
  if (ending == STAGE_LOST && end_delay <= 256) {
    u8 y = end_delay > 129 ? end_delay - 40 : 89;
    notice(0x79, 4, 88, y);
  }
  if (!(combat_frame & 31)) {
    enqueue(0x3f05, (combat_frame & 32) ? 60 : 18);
    enqueue(0x3f06, (combat_frame & 32) ? 18 : 60);
  }
  draw_actors(combat_frame);
  if ((ending == STAGE_WON && end_delay == 128) || (ending == STAGE_LOST && end_delay == 256)) {
    STOP_CUE(PLAYER_MOTOR);
    STOP_CUE(ENEMY_MOTOR);
    motor = 0;
    clock_high = ending == STAGE_WON ? 0 : 254;
    restart_battle_clock();
  }
  if (demo && ending) {
    title();
    return;
  }
  if (ending && !end_delay)
    result();
}
static void edit(void) {
  u8 p = press[0], held_dir = pads[0] & 15, step = p & 15;
  if (held_dir) {
    editor_painted = 0;
    if (++repeat_delay == 20) {
      repeat_delay = 15;
      step = held_dir;
    }
  } else {
    repeat_delay = 0;
    if (p & FIRE) {
      if (editor_painted)
        brush = (brush + ((p & 128) ? 1 : 13)) % 14;
      editor_painted = 1;
    }
  }
  if (step) {
    u8 d = pad_direction(step);
    if (d == 0 && cursor_y)
      --cursor_y;
    if (d == 1 && cursor_x)
      --cursor_x;
    if (d == 2 && cursor_y < 12)
      ++cursor_y;
    if (d == 3 && cursor_x < 12)
      ++cursor_x;
  }
  if ((p | pads[0]) & FIRE) {
    u8 i = cursor_y * 13 + cursor_x, k = decode(brush);
    design[i] = board[i] = k;
    if (!(p & START)) {
      u16 addr = 0x2042u + (u16)cursor_y * 64 + cursor_x * 2;
      for (u8 q = 0; q < 4; q++)
        enqueue(addr + (q & 1) + (q >> 1) * 32, (k & (1 << q)) ? terrain_tiles[k >> 4] : 0);
      u8 x = (cursor_x + 1) >> 1, y = (cursor_y + 1) >> 1;
      enqueue(0x23c0u + y * 8 + x, attribute(x, y));
    }
  }
  if (p & START) {
    ++editor_visits;
    title();
    title_scroll = 0;
    title_cursor();
    return;
  }
  editor_cursor();
}
static void start_selection() {
  stage = 0;
  if (selection == 2) {
    if (editor_visits)
      memcpy(board, design, sizeof board);
    else {
      memset(board, 0, sizeof board);
      fortress(BRICK);
      memcpy(design, board, sizeof design);
    }
    mode = EDIT;
    brush = editor_painted = repeat_delay = 0;
    cursor_x = cursor_y = 0;
    field_screen();
  } else {
    players = selection + 1;
    lives[0] = lives[1] = 3;
    scores[0] = scores[1] = 0;
    memset(score_digits, 0, sizeof(score_digits));
    next_life[0] = next_life[1] = 20000ul;
    tanks[0].stars = tanks[1].stars = 0;
    going_next = 0;
    close_curtain();
  }
}
// C49C waits two 64-frame intervals before printing the first line. C575
// displays seven four-frame poses, then lowers the final sprite to Y=$F8.
static void credits() {
  int n = ++secret_frame;
  pending[0] = pending[1] = 0;
  screen.blank = 0;
  if (n <= 640) {
    if (!(n & 63)) {
      clock_origin = video_clock;
      if (n >= 128 && n <= 320) {
        constexpr const char *lines[] = {"THIS PROGRAM WAS", "WRITTEN BY", "OPEN-REACH",
                                         "WHO LOVES NORIKO"};
        text(8, 4 + n / 32, lines[n / 64 - 2]);
      } else if (n >= 384)
        text(8 + (n - 384) / 64, 16, "\x69");
    }
    return;
  }
  hide_sprites();
  if (n <= 668) {
    int pose = (n - 641) / 4;
    notice(0xa1 + 4 * (pose <= 3 ? pose : 6 - pose), 2, 96, 6);
  } else if (n <= 886) {
    sprite(96, 6 + n - 668, 0x9d, 1);
    sprite(104, 6 + n - 668, 0x9f, 1);
  } else {
    // C55D clears the constructed field before dispatching the selected mode.
    memset(design, 0, sizeof design);
    memset(outgoing.table, 0, sizeof outgoing.table);
    for (int y = 0; y < 30; ++y)
      memset(outgoing.table + y * 32, 0x11, 32);
    for (int y = 2; y < 28; ++y)
      memset(outgoing.table + y * 32 + 2, 0, 26);
    start_selection();
  }
}
static void update() {
  for (int i = 0; i < 2; i++) {
    pads[i] = held[i];
    press[i] = pending[i];
    pending[i] = 0;
  }
  frame = video_clock;
  switch (mode) {
  case TITLE:
    if (title_scroll) {
      if (++title_scroll == 240 || (press[0] & (START | SELECT))) {
        title_scroll = 0;
        title_cursor();
        battle_ticks = 640 - ((frame - clock_origin) & 63);
      }
      break;
    }
    if (!editor_visits && battle_ticks && !--battle_ticks) {
      title_players = players;
      demo = 1;
      players = 2;
      stage = 29;
      lives[0] = lives[1] = 3;
      tanks[0].stars = tanks[1].stars = 0;
      start_stage();
      break;
    }
    if (press[0] & SELECT) {
      battle_ticks = 640 - ((frame - clock_origin) & 63);
      selection = (selection + 1) % 3;
    }
    // CA04 counts edges on port 2 while the direction on port 1 is held.
    if ((pads[0] & 4) && (press[1] & 128))
      secret_keys += 16;
    if ((pads[0] & 1) && (press[1] & 64))
      --secret_keys;
    title_cursor();
    if (press[0] & START) {
      if (editor_visits == 7 && secret_keys == 0x74) {
        begin_screen();
        secret_frame = 0;
        enter(Credits);
      } else
        start_selection();
    }
    break;
  case CHOOSE_STAGE:
    if ((press[0] & FIRE) || ((pads[0] & FIRE) && !((frame - clock_origin) & 7))) {
      clock_origin = frame;
      if (pads[0] & 128) {
        if (stage < 34)
          ++stage;
      } else if (stage)
        --stage;
      stage_label();
    }
    if (press[0] & START)
      start_stage();
    break;
  case FIELD:
    play();
    // Start takes effect after this update. A terminal hit takes precedence.
    if (demo || ending || phase != Running || mode != FIELD || !(press[0] & START))
      break;
    mode = PAUSE;
    PLAY_CUE(MUSIC_PAUSE);
    audio_paused = 1;
    break;
  case EDIT:
    edit();
    break;
  case PAUSE:
    hide_sprites();
    draw_actors(frame - clock_origin);
    if (press[0] & START) {
      mode = FIELD;
      audio_paused = 0;
    }
    break;
  case RESULT:
  case OVER:
    tally();
    break;
  case GAME_OVER_PAGE:
    if (!playing(OVER_PULSE1) || (press[0] & (START | SELECT)))
      finish_game();
    break;
  case RECORD_PAGE: {
    static const u8 colors[] = {15, 18, 0, 48};
    enqueue(0x3f01, colors[(frame - clock_origin) & 3]);
    if (!playing(RECORD_PULSE1))
      title();
    break;
  }
  }
  if (mode == PAUSE && ((frame - clock_origin) & 16))
    notice(0x17, 5, 84, 104);
}

#include "actors.inc"
#include "graphics.inc"
#include "sound.inc"

static bool demo_barrage() {
  int count = 0;
  for (const auto &shot : shots)
    count += shot.active;
  return count >= 6;
}

// One transition tick per display frame. Input edges accumulate while a page
// is being prepared. Consume them once, on the next interactive update.
void advance() {
  if (phase != Running || elapsed != 255)
    ++elapsed;
  switch (phase) {
  case Credits:
    credits();
    break;
  case Boot:
    if (ticks == 20)
      title();
    break;
  case Running: {
    screen.blank = 0;
    u8 before = rng_index;
    update();
    // The busy attract-mode update can span two display fields while
    // dropping a pickup or drawing it alongside six projectiles.
    if (demo && mode == FIELD && bonus && shield_sprites &&
        (u8(rng_index - before) >= 11 ||
         (demo_barrage() && u8(rng_index - before) >= 6 && (combat_frame & 15) == 8)))
      demo_wait = 1;
    break;
  }
  case Closed: {
    u8 y = elapsed - 1;
    memset(screen.table + 32 * y, 0x11, 32);
    memset(screen.table + (29 - y) * 32, 0x11, 32);
    if (elapsed == 16) {
      stage_label();
      if (going_next)
        enter(Transition, 1);
      else {
        mode = CHOOSE_STAGE;
        enter(Running);
      }
    }
    break;
  }
  case Transition:
    if (delay)
      start_stage();
    else {
      going_next = 1;
      close_curtain();
    }
    break;
  case Loading:
    if (elapsed <= delay)
      break;
    if (elapsed <= delay + 64) {
      u8 i = elapsed - delay - 1;
      screen.table[960 + i] = attribute(i & 7, i >> 3);
    } else {
      enter(Reveal);
      elapsed = 0;
    }
    break;
  case Reveal:
    if (elapsed <= 16) {
      int y = 16 - elapsed;
      arena_row(screen.table + y * 32, y);
      arena_row(screen.table + (29 - y) * 32, 29 - y);
    }
    if (elapsed == 16)
      spawn_players();
    if (elapsed >= 17)
      open_panel(elapsed - 17);
    if (elapsed == 18)
      ready();
    break;
  case LossDelay:
    if (elapsed == 3)
      game_over_page();
    break;
  case DemoIntro:
    if (elapsed == 19)
      screen.blank = 0;
    if (elapsed == 20) {
      screen.blank = 1;
      draw_demo_bricks();
    }
    if (elapsed == 21)
      screen.blank = 0;
    if (elapsed == 22)
      spawn_players();
    if (elapsed == 23 || elapsed == 24)
      open_panel(elapsed - 23);
    if (elapsed == 26)
      ready();
    break;
  case ShowPage:
    if (elapsed == 3)
      mode = page_mode;
    if (elapsed == delay) {
      screen.blank = mode == GAME_OVER_PAGE;
      if (mode == GAME_OVER_PAGE || mode == RECORD_PAGE) {
        battle_ticks = 0;
        int first = mode == GAME_OVER_PAGE ? OVER_PULSE1 : RECORD_PULSE1;
        for (int i = 0; i < 3; i++)
          PLAY_CUE(first + i);
      }
      enter(Running);
    }
    break;
  }
}
#include "state.inc"
