// Check what made it to the display, including attribute selection and palette.
// Tile numbers below refer to the independently pinned upper CHR table.
static void glyphs(int x, int y, const char *text, int foreground) {
  const auto image = game_framebuffer(0);
  for (; *text; ++text, ++x) {
    u8 id = *text;
    REQUIRE(visible.table[y * 32 + x] == id);
    for (int j = 0; j < 8; ++j)
      for (int i = 0; i < 8; ++i) {
        const bool ink = (tiles[256 + id][j] | tiles[256 + id][j + 8]) & (128 >> i);
        REQUIRE(image[(y * 8 + j) * 256 + x * 8 + i] == rgb[ink ? foreground : 15]);
      }
  }
}
static const u8 *find_sprite(const u8 *sprites, int tile) {
  for (int i = 0; i < 256; i += 4)
    if (sprites[i] != 255 && sprites[i+1] == tile) return sprites+i;
  return nullptr;
}
static void display_test() {
  game_reset();
  tap(0, 300);
  glyphs(2, 3, "\x5e\x6b", 48);
  glyphs(11, 17, "1 PLAYER", 48);
  glyphs(11, 19, "2 PLAYERS", 48);
  glyphs(11, 21, "CONSTRUCTION", 48);
  tap(0, 800);
  REQUIRE(demo && mode == FIELD);
  // C3B5 / C859. The demo uses both player labels and stage 30.
  const auto table = visible.table;
  REQUIRE(!memcmp(table + 17 * 32 + 29, "\x58\x13", 2));
  REQUIRE(!memcmp(table + 20 * 32 + 29, "\x5a\x13", 2));
  REQUIRE(!memcmp(table + 23 * 32 + 29, "\x6c\xfc", 2));
  REQUIRE(!memcmp(table + 24 * 32 + 29, "\x6d\xfd", 2));
  REQUIRE(!memcmp(table + 25 * 32 + 29, "\x71\x6e", 2));
  REQUIRE(visible.colors[1] == 0x17 && visible.colors[2] == 6);
  int flag = 0;
  auto image = game_framebuffer(0);
  for (int y = 184; y < 200; ++y)
    for (int x = 232; x < 248; ++x)
      flag += image[y * 256 + x] == rgb[23];
  REQUIRE(flag > 0);

  game_reset();
  tap(0, 300);
  tap(8, 45);
  REQUIRE(!memcmp(visible.table + 0x1cc, "\x23\x24\x25\x26\x27\x11\x11\x6f", 8));
  tap(8, 160);
  tap(8);
  int shown = 0;
  for (int f = 0; f < 32; ++f) {
    game_step(0, 0);
    if (!find_sprite(visible.sprites, 0x17)) continue;
    ++shown;
    for (int i = 0; i < 5; ++i) {
      auto s = find_sprite(visible.sprites, 0x17 + i * 2);
      REQUIRE(s && s[0] == 120 && s[2] == 3 && s[3] == 100 + 8 * i);
    }
  }
  REQUIRE(shown == 16);

  // CEE5 and D0D9. Exercise both winners, tie, elimination, and rollover.
  for (int scenario = 0; scenario < 6; ++scenario) {
    game_reset();
    players = 2;
    int side = scenario & 1;
    lives[0] = lives[1] = 2;
    if (scenario == 3) lives[side] = 0;
    kills[side][0] = 5;
    kills[side ^ 1][0] = scenario == 2 ? 5 : 1;
    if (scenario == 4) {
      scores[0] = 9999500;
      memcpy(score_digits[0], "\x09\x09\x09\x09\x05\0\0", 7);
    } else if (scenario == 5) {
      scores[1] = 999500;
      memcpy(score_digits[1], "\x00\x09\x09\x09\x05\0\0", 7);
    } else {
      award(side, 5);
    }
    ending = STAGE_WON;
    result();
    for (int f = 0; f < 480 && tally_row < 6; ++f) game_step(0, 0);
    REQUIRE(tally_row == 6);
    tap(0);
    glyphs(3, 7, "\x5e\x6bPLAYER", 22);
    glyphs(21, 7, "\x5f\x6bPLAYER", 22);
    for (int row = 12; row <= 21; row += 3) {
      glyphs(8, row, "PTS", 48);
      glyphs(26, row, "PTS", 48);
      REQUIRE(!visible.table[32 * row + 7] && !visible.table[32 * row + 25]);
      REQUIRE(visible.table[32 * row + 6] == '0' && visible.table[32 * row + 24] == '0');
    }
    for (int p = 0; p < 2; ++p) {
      int x = p ? 22 : 3;
      if (p == side && scenario != 2 && scenario != 3) {
        glyphs(x, 25, "BONUS\x15", 22);
        glyphs(x, 26, "1000", 48);
        glyphs(x + 5, 26, "PTS", 48);
        REQUIRE(scores[p] == (scenario == 5 ? 1000500u : scenario == 4 ? 500u : 1500u));
        glyphs(p ? 23 : 5, 9, scenario >= 4 ? "   500" : "  1500", 39);
        REQUIRE(visible.table[9 * 32 + (p ? 22 : 4)] == 0);
      } else {
        REQUIRE(!visible.table[25 * 32 + x] && !visible.table[26 * 32 + x + 5]);
      }
    }
  }
}

// CC90, CCB2 and C331. The panel remains empty while the two curtains open.
static void curtain_test() {
  for (int count = 1; count <= 2; ++count) {
    game_reset();
    tap(0, 300);
    if (count == 2) tap(4);
    tap(8, 2);
    for (int n = 1; n <= 16; ++n) {
      game_step(0, 0);
      for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 32; ++x)
          REQUIRE(screen.table[32*y+x] == (y < n || y >= 30-n ? 0x11 : 0));
    }
    tap(0);
    const auto image = game_framebuffer(0);
    for (int y = 0; y < 240; ++y)
      for (int x = 0; x < 256; ++x)
        if (y/8 != 14 || x/8 < 12 || x/8 > 19)
          REQUIRE(image[y*256+x] == rgb[0]);
    tap(8, 2);
    for (int f = 0; f < 120 && phase != Reveal; ++f) game_step(0, 0);
    REQUIRE(phase == Reveal);
    for (int n = 0; n < 16; ++n) {
      game_step(0, 0);
      for (int y = 0; y < 30; ++y)
        for (int x = 28; x < 32; ++x) REQUIRE(screen.table[32*y+x] == 0x11);
    }
    int times[5] = {};
    for (int n = 1; n <= 12; ++n) {
      game_step(0, 0);
      const int rows[] = {3,17,23,25,18};
      for (int i = 0; i < 5; ++i)
        if (!times[i] && visible.table[rows[i]*32+30] != 0x11) times[i] = n;
    }
    REQUIRE(times[0] && times[0] < times[1] && times[1] < times[2]);
    REQUIRE(times[2] == times[3] && times[3] < times[4]);
    REQUIRE(visible.table[20*32+29] == (count == 2 ? 0x5a : 0x11));
  }
}

static void title_return_test() {
  for (int count = 1; count <= 2; ++count) {
    game_reset();
    players = count;
    selection = count - 1;
    tap(0, 300);
    u8 top[32];
    memcpy(top, visible.table + 96, 32);
    tap(0, 800);
    REQUIRE(demo);
    tap(8, 45);
    for (int n = count; n <= 2; ++n) tap(4);
    tap(8, 40);
    REQUIRE(mode == EDIT);
    tap(8, 35);
    REQUIRE(mode == TITLE && selection == 2);
    REQUIRE(!memcmp(top, visible.table + 96, 32));
  }
}

static void scores_test() {
  game_reset();
  players = 2;
  scores[0] = 1234500;
  scores[1] = 1000000;
  high_score = 7654300;
  memcpy(score_digits[0], "\1\2\3\4\5\0\0", 7);
  score_digits[1][0] = 1;
  memcpy(high_digits, "\7\6\5\4\3\0\0", 7);
  tap(0, 300);
  glyphs(2, 3, "\x5e\x6b" "234500", 48);
  glyphs(11, 3, "HI\x6b" "654300", 48);
  glyphs(21, 3, "\x5f\x6b", 48);
  glyphs(27, 3, "00", 48);
  ending = STAGE_WON;
  result();
  tap(0, 20);
  glyphs(18, 3, "654300", 39);
  glyphs(5, 9, "234500", 39);
  glyphs(28, 9, "0", 39);
  REQUIRE(visible.table[9*32+4] == 0 && visible.table[9*32+22] == 0);
}

static void over_test() {
  game_reset();
  draw_game_over();
  tap(0, 12);
  REQUIRE(!memcmp(visible.colors, palettes, 16));
  const auto image = game_framebuffer(0);
  int shades[3] = {};
  for (int i = 0; i < 256*240; ++i) {
    if (image[i] == rgb[15]) continue;
    if (image[i] == rgb[23]) ++shades[0];
    else if (image[i] == rgb[6]) ++shades[1];
    else if (image[i] == rgb[0]) ++shades[2];
    else REQUIRE(false);
  }
  REQUIRE(shades[0] && shades[1] && shades[2]);
}

// DA93 starts at byte 4 and changes direction on each field. Test wrap at
// byte 0 as well as which two of five overlapping tanks get clipped.
static void priority_test() {
  game_reset();
  mode = FIELD;
  for (int n = 0; n < 5; ++n) {
    tanks[n].alive = ACTIVE;
    tanks[n].hp = 1;
    tanks[n].x = 16*n;
    tanks[n].y = 80;
  }
  for (int odd = 0; odd < 2; ++odd) {
    frame = odd;
    hide_sprites();
    render_tanks();
    for (int i = 0; i < 10; ++i) {
      const int index = (4 + (odd ? -4 : 4)*i) & 255;
      REQUIRE(OAM[index] == 96 && OAM[index+3] == 16 + i*8);
    }
    visible.blank = 0;
    memcpy(visible.sprites, OAM, 256);
    const auto image = game_framebuffer(0);
    for (int i = 0; i < 10; ++i) {
      int count = 0;
      for (int y = 97; y <= 112; ++y)
        for (int x = 16+i*8; x < 24+i*8; ++x)
          count += image[y*256+x] != rgb[15];
      REQUIRE(bool(count) == (odd ? i != 2 && i != 3 : i < 8));
    }
  }
}

static void layering_test() {
  game_reset();
  mode = FIELD;
  players = 1;
  has_trees = 1;
  board[70] = 0x4a; // Only the right column is behind foliage.
  auto &tank = tanks[0];
  tank.x = tank.y = 80;
  tank.alive = ACTIVE;
  tank.shield = 64;
  shots[0] = {83, 86, 0, 1};
  shots[9] = {91, 86, 1, 1};
  bonus_x = bonus_y = 80;
  bonus = 1;
  hide_sprites();
  shield_positions();
  draw_actors(8);
  // E27C, E23B, E0D8 and DEA6. Check both tile order and priority.
  const u8 expected[] = {0x29, 0x2b, 0x81, 0x83, 0xb7, 0xb1, 0, 2};
  const u8 attr[] = {2, 34, 2, 2, 34, 2, 0, 32};
  for (int i = 0; i < 8; ++i) {
    REQUIRE(OAM[5+4*i] == expected[i]);
    REQUIRE(OAM[6+4*i] == attr[i]);
  }
  board[70] = 0x45;
  hide_sprites();
  tank.alive = SPAWNING;
  render_tanks();
  REQUIRE(OAM[6] == 35 && OAM[10] == 35);
  hide_sprites();
  tank.alive = BLAST_START;
  render_tanks();
  REQUIRE(OAM[6] == 3 && OAM[10] == 3);
}

static void pause_visuals_test() {
  game_reset();
  tap(0, 300);
  tap(8, 45);
  tap(8, 160);
  tap(8);
  REQUIRE(mode == PAUSE && tanks[0].shield);
  bonus = 1;
  bonus_x = bonus_y = 48;
  bonus_code = 0;
  int blinking = 0;
  auto life = tanks[0].shield;
  auto tick = battle_ticks;
  auto position = tanks[0];
  for (int i = 0; i < 64; ++i) {
    game_step(0,0);
    blinking += find_sprite(OAM, 0x81) != nullptr;
    REQUIRE(!find_sprite(OAM, 0x29) && !find_sprite(OAM, 0x2d));
  }
  REQUIRE(blinking == 32 && battle_ticks == tick && tanks[0].shield == life);
  REQUIRE(tanks[0].x == position.x && tanks[0].y == position.y);
  bonus_points = 3;
  tap(0, 3);
  REQUIRE(!bonus_x && !bonus_points && !find_sprite(OAM, 0x3b));
  tap(1 | 128);
  tap(8);
  REQUIRE(mode == FIELD && !shots[0].active);
  REQUIRE(tanks[0].x == position.x && tanks[0].y == position.y);
}

static void secret_test() {
  game_reset();
  tap(0, 300);
  tap(4);
  tap(4);
  for (int n = 0; n < 7; ++n) {
    tap(8, 35);
    REQUIRE(mode == EDIT);
    tap(8, 20);
    REQUIRE(mode == TITLE);
  }
  tap(4);
  // CA04. Holding A for multiple frames must only add 0x10 once.
  auto chord = [](int one, int two) {
    for (int n = 0; n < 3; ++n) game_step(one,two);
    tap(0, 3);
  };
  for (int i = 0; i < 8; ++i) chord(32,1);
  for (int i = 0; i < 11; ++i) chord(128,2);
  Snapshot before;
  save(before);
  tap(8, 35);
  REQUIRE(mode == CHOOSE_STAGE);
  REQUIRE(game_load(before.data, bytes));
  chord(128,2);
  tap(8, 145);
  glyphs(8,8,"THIS PROGRAM WAS",48);
  tap(0, 64);
  glyphs(8,10,"WRITTEN BY",48);
  tap(0, 64);
  glyphs(8,12,"OPEN\x6b" "REACH",48);
  tap(0, 64);
  glyphs(8,14,"WHO LOVES NORIKO",48);
  tap(0, 320);
  glyphs(8,16,"\x69\x69\x69\x69\x69",48);
  REQUIRE(find_sprite(visible.sprites, 0xad));
  tap(0, 80);
  auto marker = find_sprite(visible.sprites, 0x9d);
  REQUIRE(marker && marker[2] == 1 && marker[3] == 112);
  save(before);
  tap(0, 65);
  Snapshot after;
  save(after);
  REQUIRE(game_rewind());
  REQUIRE(find_sprite(visible.sprites, 0x9d));
  REQUIRE(game_load(before.data, bytes));
  tap(0, 65);
  REQUIRE(!memcmp(after.data, game_save(), bytes));
  tap(0, 140);
  REQUIRE(mode == CHOOSE_STAGE && players == 1);
}

// Observe complete nametables in addition to testing the rendered pixels.
static void pages() {
  game_init(48000);
  close_curtain();
  tap(0, 24);
  fwrite(visible.colors, 1, 16, stdout);
  draw_game_over();
  tap(0, 16);
  fwrite(visible.table, 1, 1024, stdout);
  scores[0] = 1234500;
  memcpy(score_digits[0], "\1\2\3\4\5\0\0", 7);
  finish_game();
  tap(0, 25);
  REQUIRE(mode == RECORD_PAGE && high_score == 1234500);
  fwrite(visible.table, 1, 1024, stdout);
  u8 palette[4][4];
  for (int i = 0; i < 4; ++i) {
    game_step(0, 0);
    // One field to transfer the queue and another to present it.
    memcpy(palette[(frame - clock_origin - 2) & 3], visible.colors, 4);
  }
  fwrite(palette, 1, sizeof palette, stdout);
}
