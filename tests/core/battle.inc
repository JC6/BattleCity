// Enter normally, then isolate the last part of the wave on a clear field.
static void battle_setup(int count = 1) {
  game_reset();
  tap(0, 300);
  if (count == 2)
    tap(4);
  tap(8, 45);
  tap(8, 170);
  REQUIRE(mode == FIELD && players == count);
  memset(tanks, 0, sizeof tanks);
  memset(shots, 0, sizeof shots);
  memset(shot_blast, 0, sizeof shot_blast);
  memset(board, 0, sizeof board);
  fortress(BRICK);
  spawned = 20;
  for (int p = 0; p < count; ++p) {
    tanks[p].x = p ? 128 : 32;
    tanks[p].y = 168;
    tanks[p].alive = ACTIVE;
  }
}

static void hit_base() {
  shots[2] = {102, 194, 2, 1};
  shot_fast[2] = 1;
  game_step(0, 0);
  REQUIRE(audio_commands[BASE_BLAST] && audio_commands[PLAYER_BLAST]);
}

// EA17 leaves bullets in flight. C728 starts the wait, C273 checks lives after tallying.
static void last_shot_test() {
  for (int scenario = 0; scenario < 3; ++scenario) {
    battle_setup(scenario ? 2 : 1);
    lives[0] = 1;
    if (scenario == 1)
      tanks[1].alive = lives[1] = 0;
    defeated = kills[0][0] = 19;
    tanks[2].x = 32;
    tanks[2].dir = 2;
    tanks[2].hp = tanks[2].alive = ACTIVE;
    fire(2);
    bonus = 5;
    bonus_x = 24;
    bonus_y = 168;
    tap(0, 50);
    REQUIRE(defeated == 20 && shots[2].active && lives[0] == 1);
    tap(0, 70);
    REQUIRE(!lives[0] && !tanks[0].alive);
    for (int f = 0; f < 800 && mode != GAME_OVER_PAGE && !(stage && mode == FIELD); ++f)
      game_step(0, 0);
    if (scenario == 2)
      REQUIRE(stage == 1 && mode == FIELD && !tanks[0].alive && tanks[1].alive);
    else
      REQUIRE(stage == 0 && mode == GAME_OVER_PAGE);
  }
  battle_setup();
  defeated = 20;
  game_step(0, 0);
  hit_base();
  tap(0, 127);
  REQUIRE(phase == ShowPage && page_mode == OVER);
}

static void base_test() {
  battle_setup();
  hit_base();
  REQUIRE(shot_blast[2] == 9 && entropy(0x68) == 39);
  // E306 through E362. First sprite starts at OAM byte 4 in either scan order.
  constexpr u8 sequence[] = {0, 0xf1, 0xf5, 0xf9, 0xd1, 0xe1, 0xd1, 0xf9, 0xf5, 0xf1};
  for (int remaining = 38; remaining >= 0; --remaining) {
    game_step(0, 0);
    REQUIRE(entropy(0x68) == remaining && !audio_commands[BASE_BLAST]);
    u8 first = sequence[remaining / 4];
    bool large = first == 0xd1 || first == 0xe1;
    int columns = !first ? 0 : large ? 8 : 2;
    for (int i = 0; i < columns; ++i) {
      const u8 *s = OAM + u8(4 + i * sprite_step());
      REQUIRE(s[0] == (large ? 200 + (i / 4) * 16 : 208));
      REQUIRE(s[1] == first + 2 * i && s[2] == 3);
      REQUIRE(s[3] == (large ? 104 + (i % 4) * 8 : 112 + i * 8));
    }
    if (!first)
      REQUIRE(!find_sprite(OAM, 0xf1) && !find_sprite(OAM, 0xf9));
    if (remaining == 30) {
      REQUIRE(visible.table[0x34e] == 0xcc && visible.table[0x36f] == 0xcf);
      shots[3] = {102, 194, 2, 1};
      shot_fast[3] = 1;
    }
    if (remaining == 29)
      REQUIRE(shots[3].active && !shot_blast[3]);
  }
  tap(0, 256);
  REQUIRE(phase == ShowPage && page_mode == OVER);

  battle_setup();
  hit_base();
  tap(0, 8);
  tap(8, 2);
  REQUIRE(mode == PAUSE && entropy(0x68) == 29);
  tap(0, 70);
  REQUIRE(entropy(0x68) == 29 && !find_sprite(OAM, 0xf9));
  tap(8, 3);
  REQUIRE(mode == FIELD && entropy(0x68) == 28 && find_sprite(OAM, 0xf9));
}

// D43C advances both counters during pause. DBF5, E27C and E2A9 only
// consume a timer unit on a running frame at a multiple of 64.
static void battle_clock_test() {
  // E3C1 runs before E27C, including when spawning on a timer boundary.
  battle_setup();
  tap(0, 64 - (combat_frame & 63) - 1);
  tanks[0].alive = ACTIVE + 1;
  game_step(0, 0);
  REQUIRE(tanks[0].alive == ACTIVE && tanks[0].shield == 2);
  tap(0, 127);
  REQUIRE(tanks[0].shield == 1);
  game_step(0, 0);
  REQUIRE(!tanks[0].shield && find_sprite(OAM, 0x29));

  constexpr int pauses[] = {1, 20, 63, 64, 65, 128, 255, 256};
  for (int duration : pauses) {
    battle_setup();
    tap(0, 64 + 34 - (combat_frame & 63));
    constexpr int items[] = {2, 3, 6};
    for (int item : items) {
      bonus = item;
      collect_bonus(0);
    }
    tap(8, 2);
    REQUIRE(mode == PAUSE && (combat_frame & 63) == 36);
    int start = clock_high;
    for (int f = 1; f <= duration; ++f) {
      if (f == duration)
        pending[0] = START;
      game_step(0, 0);
      REQUIRE(clock_high == u8(start + (36 + f) / 64));
    }
    REQUIRE(mode == FIELD);
    int units = 0;
    for (int f = 1; units < 20; ++f) {
      game_step(0, 0);
      if ((36 + duration + f) % 64 == 0)
        ++units;
      REQUIRE(bool(tanks[0].shield) == (units < 10));
      REQUIRE(bool(freeze) == (units < 10));
      REQUIRE(bool(fortify) == (units < 20));
    }
  }

  // DE72 switches to the HQ when the high counter exceeds interval / 4.
  battle_setup();
  clock_high = spawn_interval() / 4;
  tap(8, 2);
  tap(0, 128);
  tap(8, 2);
  request_direction(2);
  REQUIRE(tanks[2].decision == FOLLOW_BASE);
}

static void pickup_test() {
  battle_setup();
  defeated = 20;
  game_step(0, 0);
  bonus = 6;
  bonus_x = 24;
  bonus_y = 168;
  game_step(0, 0);
  REQUIRE(scores[0] == 500 && terrain(88, 192) == STEEL);

  battle_setup();
  bonus = 4;
  bonus_x = 24;
  bonus_y = 168;
  game_step(0, 0);
  REQUIRE(lives[0] == 4 && hud_dirty && audio_commands[PICKUP_SOUND]);
  game_step(0, 0);
  REQUIRE(!hud_dirty && screen.table[0x25e] == 0x70);
  game_step(0, 0);
  REQUIRE(screen.table[0x25e] == 0x71);

  for (int destroyed = 0; destroyed <= 1; ++destroyed) {
    battle_setup();
    if (destroyed)
      hit_base();
    scores[0] = 19900;
    score_digits[0][2] = 1;
    score_digits[0][3] = score_digits[0][4] = 9;
    tanks[3].alive = tanks[3].hp = ACTIVE;
    tanks[3].x = 64;
    tanks[3].y = 128;
    shots[0] = {70, 144, 0, 1};
    shot_fast[0] = 1;
    game_step(0, 0);
    REQUIRE(scores[0] == 20000 && lives[0] == 4 - destroyed);
    REQUIRE(audio_commands[LIFE_PULSE1] == !destroyed);
    REQUIRE(audio_commands[LIFE_PULSE2] == !destroyed);
  }
}

// A snapshot exactly on the rewind boundary must replay the same 60 fields
// both from the in-memory history and from a new instance loading the slot.
static void battle_snapshot_test() {
  for (int scenario = 0; scenario < 4; ++scenario) {
    battle_setup();
    tap(0, 58 - ticks % 60);
    if (scenario == 0) {
      game_step(0, 0);
      hit_base();
    } else if (scenario == 1) {
      tap(8, 2);
      REQUIRE(mode == PAUSE);
    } else {
      if (scenario == 2) {
        bonus = 3;
        bonus_x = 24;
        bonus_y = 168;
      } else {
        defeated = 20;
      }
      tap(0, 2);
      REQUIRE(scenario == 2 ? freeze : settling);
    }
    REQUIRE(ticks % 60 == 0);
    Snapshot saved, expected;
    save(saved);
    auto advance_second = [scenario]() {
      tap(0, 9);
      tap(scenario == 1 ? 8 : 0, 51);
    };
    advance_second();
    save(expected);
    REQUIRE(game_rewind() && !memcmp(game_save(), saved.data, bytes));
    advance_second();
    REQUIRE(!memcmp(game_save(), expected.data, bytes));
    game_reset();
    REQUIRE(game_load(saved.data, bytes));
    advance_second();
    REQUIRE(!memcmp(game_save(), expected.data, bytes));
  }
}

static void demo_timing_test() {
  for (int option = 0; option < 3; ++option) {
    game_reset();
    for (int f = 0; f < 1200 && !(demo && spawned); ++f)
      game_step((option && f == 300) || (option == 2 && f == 306) ? 4 : 0, 0);
    REQUIRE(demo && selection == option && spawned == 1);
    tap(0, option ? 50 : 70);
    REQUIRE(spawned == 1);
    game_step(0, 0);
    REQUIRE(spawned == 2);
    hit_base();
    tap(0, 38);
    REQUIRE(demo && entropy(0x68) == 1);
    game_step(0, 0);
    REQUIRE(!demo && page_mode == TITLE);
  }
}
