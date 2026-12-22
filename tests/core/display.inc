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
    const u8 *s = visible.sprites + paused_sprites;
    if (s[0] == 255) continue;
    ++shown;
    for (int i = 0; i < 5; ++i, s += 4)
      REQUIRE(s[0] == 120 && s[1] == 0x17 + i * 2 && s[2] == 3 && s[3] == 100 + 8 * i);
  }
  REQUIRE(shown == 16);

  // CEE5 and D0D9. Exercise both winners, tie, elimination, and rollover.
  for (int scenario = 0; scenario < 5; ++scenario) {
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
        REQUIRE(scores[p] == (scenario == 4 ? 500u : 1500u));
        glyphs(p ? 22 : 4, 9, scenario == 4 ? "    500" : "   1500", 39);
      } else {
        REQUIRE(!visible.table[25 * 32 + x] && !visible.table[26 * 32 + x + 5]);
      }
    }
  }
}
