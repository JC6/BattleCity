constexpr u32 rgb[] = {
    0xff626262, 0xffb40000, 0xffa00000, 0xffb1003d, 0xff740069, 0xff00005b, 0xff00005d, 0xff001840,
    0xff002f10, 0xff084a08, 0xff006700, 0xff124200, 0xff6d2800, 0xff000000, 0xff000000, 0xff000000,
    0xffa5a5a5, 0xffff4000, 0xffdc0e22, 0xffff476b, 0xffd7009f, 0xff680ad7, 0xff0019bc, 0xff004093,
    0xff006a5b, 0xff008c03, 0xff00ab00, 0xff2c8800, 0xffa47200, 0xff000000, 0xff000000, 0xff000000,
    0xfff8f8f8, 0xffffab3c, 0xffff7981, 0xffff5bc5, 0xffff48f2, 0xffdf49ff, 0xff476dff, 0xff00b4f7,
    0xff00e0ff, 0xff00e375, 0xff03f42b, 0xff78b82e, 0xffe5e218, 0xff787878, 0xff000000, 0xff000000,
    0xffffffff, 0xfffff2be, 0xfff8b8b8, 0xfff8b8d8, 0xffffb6ff, 0xffffc3ff, 0xffc7d1ff, 0xff9adaff,
    0xff88edf8, 0xff83ffdd, 0xffb8f8b8, 0xfff5f8ac, 0xffffffb0, 0xfff8d8f8, 0xff000000, 0xff000000};
void draw_demo_bricks() {
  brick_word(26, 70, "BATTLE");
  brick_word(60, 120, "CITY");
  for (u8 y = 7; y <= 16; ++y)
    for (u8 x = 0; x < 26; ++x) {
      u8 mask = screen.table[66 + y * 32 + x];
      if (mask && mask <= 15) {
        set_brick_parts(x * 8, y * 8, mask);
        board[block(x * 8, y * 8)] |= 16 | quadrant(x * 8, y * 8);
      }
    }
}
void notice(u8 first, u8 n, u8 x, u8 y) {
  for (int i = 0; i < n; i++)
    sprite(x + 8 * i, y, first + 2 * i, 3);
}
void quad(u8 x, u8 y, u8 tile, u8 attr, bool foliage = false) {
  for (int i = 0; i < 2; i++) {
    u8 xx = x + 8 * i;
    // DA2B only sets the shared priority bit. The right half inherits it.
    if (foliage && has_trees && terrain(xx + 3, y) == TREES)
      attr |= 32;
    sprite(xx, y, tile + i * 2, attr);
  }
}
void draw_bonus() { quad(bonus_x, bonus_y, bonus_points ? 0x3b : 0x81 + 4 * bonus_code, 2); }
void remember(const Tank &t, u8 tile, u8 attr, int offset = 24) {
  draw_x = t.x + offset;
  draw_y = t.y + offset;
  draw_tile = tile;
  draw_palette = attr;
  pointer_row = (draw_y & 56) * 4;
  field_ptr = 0x400 + (draw_y >> 3) * 32 + ((draw_x + 3) >> 3);
}
void shield_positions() {
  for (int i = players - 1; i >= 0; --i) {
    if (tanks[i].shield) {
      // E27C draws the final halo even when protection expires this frame.
      if (!(combat_frame & 63))
        --tanks[i].shield;
      shield_sprites |= slot_bits[i];
      u8 tile = 0x29 + 2 * (combat_frame & 2);
      quad(tanks[i].x, tanks[i].y, tile, 2, true);
      remember(tanks[i], tile + 2, 2);
    }
  }
}
static void large_explosion(int x, int y, u8 first) {
  for (int q = 0; q < 4; ++q)
    quad(x - 8 + 16 * (q & 1), y - 8 + 16 * (q >> 1), first + q * 4, 3);
}
void base_explosion() {
  // E2D2: expand and contract in four-frame steps around the eagle.
  int step = base_state >> 2;
  if (step > 5)
    step = 10 - step;
  if (step >= 4)
    large_explosion(96, 192, step == 4 ? 0xd1 : 0xe1);
  else if (step)
    quad(96, 192, 0xf1 + (step - 1) * 4, 3);
}
void render_tanks() {
  const u8 clock = combat_frame;
  constexpr u8 armor[] = {2, 0, 0, 1, 2, 1, 2, 2};
  constexpr u8 blast[] = {0xfb, 0xef, 0xdf, 0xfb, 0xf7, 0xf3};
  for (int i = 0; i < 8; i++) {
    const Tank &t = tanks[i];
    int x = t.x, y = t.y, n = t.alive;
    if (!n)
      continue;
    if (mode != PAUSE)
      last_drawn = i;
    if (n >= DYING) {
      bool points = i >= 2 && t.kind != 4 && n < 39;
      bool large = n >= 42 && n < 48;
      u8 tile = n >= 39 ? blast[(n - 39) / 3] - 2 : points ? 0xb9 + 4 * t.kind : 0xf1;
      if (large)
        large_explosion(x, y, n < 45 ? 0xe1 : 0xd1);
      else
        quad(x, y, tile, 3);
      if (mode != PAUSE)
        remember(t, tile + 2, 3, large ? 32 : 24);
    } else if (n > ACTIVE) {
      n = (n >= 16 ? n - 14 : n) - 8;
      u8 tile = 0xa1 | (((n < 0 ? -n : n) * 2) & 12);
      quad(x, y, tile, 3, true);
      if (mode != PAUSE)
        remember(t, tile + 2, 3);
    } else {
      int kind = i < 2 ? t.stars : 4 + t.kind;
      u8 tile = (kind << 5) | (((-t.dir) & 3) << 3) | (tread[i] >> 1);
      u8 color = i < 2       ? i
                 : t.carrier ? (clock & 8 ? 3 : 2)
                 : t.hp < 2  ? 2
                             : armor[(clock & 1) * 4 + t.hp - 1];
      if (i >= 2 || !t.stun || !(clock & 8))
        quad(x, y, tile, color, true);
      if (mode != PAUSE)
        remember(t, tile + 2, color);
    }
  }
}
void draw_shots() {
  for (int i = LIVE_SHOTS - 1; i >= 0; --i) {
    Shot &s = shots[i];
    u8 b = shot_blast[i];
    if (s.active)
      sprite(s.x - 3, s.y - 6, 0xb1 + 2 * ((-s.dir) & 3),
             has_trees && terrain(s.x, s.y - 6) == TREES ? 0x22 : 2);
    else if (b)
      quad(s.x - 6, s.y - 6, b < 4 ? 0xf9 : b < 7 ? 0xf5 : 0xf1, 3, true);
  }
}
void remember_end_shots() {
  end_sprite_x = draw_x;
  end_sprite_y = draw_y - 8;
  for (int i = 9; i >= 0; i--) {
    Shot &s = shots[i];
    u8 b = shot_blast[i];
    if (s.active) {
      draw_tile = 0xb1 + 2 * ((-s.dir) & 3);
      draw_palette = 2;
      end_sprite_x = s.x + 13;
    } else if (b) {
      draw_tile = b < 4 ? 0xfb : b < 7 ? 0xf7 : 0xf3;
      draw_palette = 3;
      draw_x = end_sprite_x = s.x + 18;
      draw_y = s.y + 18;
    } else
      continue;
    end_sprite_y = s.y + 10;
    pointer_row = ((s.y + 18) & 56) * 4;
  }
}
u32 pixels[256 * 240];
// During page changes the palette is briefly visible before the background.
// The intervals below are measured in display dots, relative to the start
// of the affected scanline. They apply to every transition of that type.
void blank_field() {
  for (auto &pixel : pixels)
    pixel = 0xff000000;
  auto span = [](int y, int begin, int end, int shade) {
    for (int x = begin; x < end; ++x)
      pixels[y * 256 + x] = rgb[shade & 63];
  };
  if (phase == Boot && elapsed >= 2 && elapsed <= 7) {
    // Power-on grey with the first tile column masked. The last field
    // includes the four palette clears before the display turns off.
    bool clearing = elapsed == 7;
    for (int y = 0; y < (clearing ? 226 : 240); ++y)
      span(y, 8, 256, 0);
    if (clearing) {
      span(220, 145, 256, 15);
      span(222, 8, 48, 15);
      span(223, 58, 178, 15);
      span(224, 197, 256, 15);
    }
  } else if (phase == ShowPage && elapsed == 4) {
    if (page_mode == TITLE) {
      for (int i = 0; i < 3; i++)
        span(215, 164 + i * 18, 182 + i * 18, outgoing.colors[1 + i]);
    } else if (page_mode == RESULT || page_mode == OVER) {
      for (int i = 0; i < 3; i++)
        span(215 + i, (players == 2 ? 191 : 198) - 8 * i, 256, outgoing.colors[3 + 4 * i]);
    }
  }
}
void render(const Picture &v, bool scan) {
  if (v.blank) {
    blank_field();
    return;
  }
  // The first field enabled mid-page shows the tail of the background
  // at the top. Sprite coordinates are screen-relative and do not scroll.
  int offset = 0;
  if (phase == DemoIntro)
    offset = elapsed == 20 ? 200 : elapsed == 22 ? 145 : 0;
  if (phase == Running && elapsed == 1 && (mode == RESULT || mode == OVER))
    offset = 169;

  u32 color[32];
  for (int i = 0; i < 32; ++i)
    color[i] = rgb[v.colors[i % 4 ? i : 0] & 63];
  for (int y = 0; y < 240; y++) {
    u32 *dst = pixels + y * 256;
    int sy = offset ? y + offset : v.scroll ? y + v.scroll - 240 : y;
    if (sy < 0) {
      for (int x = 0; x < 256; ++x)
        dst[x] = 0xff000000;
      continue;
    }
    u8 opaque[256];
    for (int col = 0; col < 32; col++) {
      auto tile = tiles[256 + (sy < 240 ? v.table[(sy >> 3) * 32 + col] : 0)];
      int attr = sy < 240 ? v.table[960 + (sy >> 5) * 8 + (col >> 2)] : 0;
      int p = ((attr >> (((sy & 16) >> 2) + (col & 2))) & 3) * 4;
      int lo = tile[sy & 7], hi = tile[8 + (sy & 7)];
      for (int n = 7; n >= 0; --n) {
        int x = col * 8 + n, index = (lo & 1) | ((hi & 1) << 1);
        opaque[x] = index ? u8(p + index) : 0;
        dst[x] = color[p + index];
        lo >>= 1;
        hi >>= 1;
      }
    }
    // Only the first eight sprite columns on a scanline participate in priority.
    int indices[8], count = 0;
    for (int i = 0; i < 256 && count < 8; i += 4)
      if (unsigned(y - v.sprites[i] - 1) < 16)
        indices[count++] = i;
    while (count) {
      int i = indices[--count];
      auto s = v.sprites + i;
      int row = y - s[0] - 1;
      if (unsigned(row) >= 16)
        continue;
      if (s[2] & 128)
        row = 15 - row;
      auto tile = tiles[(s[1] & 1) * 256 + (s[1] & 254) + (row >> 3)];
      int lo = tile[row & 7], hi = tile[8 + (row & 7)];
      for (int j = 0; j < 8; j++) {
        int x = s[3] + (s[2] & 64 ? j : 7 - j), index = (lo & 1) | ((hi & 1) << 1);
        lo >>= 1;
        hi >>= 1;
        // An earlier sprite obscures later sprites even behind opaque foliage.
        if (x < 256 && index)
          dst[x] = color[(s[2] & 32) && opaque[x] ? opaque[x] : 16 + (s[2] & 3) * 4 + index];
      }
    }
    if (scan && (y & 1))
      for (int x = 0; x < 256; x++) {
        u32 p = dst[x];
        dst[x] = 0xff000000 | (((p & 0xff00ff) * 3 >> 2) & 0xff00ff) |
                 (((p & 0xff00) * 3 >> 2) & 0xff00);
      }
  }
}
