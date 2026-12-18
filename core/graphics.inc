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
  constexpr u8 parts[] = {
      0xa0, 0x37, 0x0d, 0xbe, 0x04, 0xf3, 0x03, 0xf3, 0x03, 0x0f, 0x00, 0x3f, 0x03, 0xa0, 0xcd,
      0xa7, 0x05, 0x0f, 0xf0, 0x00, 0xf0, 0x00, 0x0f, 0x00, 0xcf, 0x04, 0xa0, 0x05, 0xaf, 0x37,
      0x0f, 0xf0, 0x00, 0xf0, 0x00, 0x0f, 0x00, 0x0f, 0x00, 0x20, 0x33, 0x21, 0x01, 0x03, 0x30,
      0x00, 0x30, 0x00, 0x33, 0x03, 0x33, 0x03, 0x00, 0x00, 0x00, 0xc0, 0x0c, 0xc8, 0x4c, 0xc8,
      0x4c, 0x48, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1e, 0x12, 0xa0, 0x05, 0xa0, 0x05, 0x5a,
      0x5a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0xa0, 0x05, 0xa0, 0x05, 0xb0, 0x07, 0x00,
      0x00, 0x00, 0x00, 0x00, 0xd2, 0x1e, 0xe8, 0x4d, 0xa0, 0x05, 0xa0, 0x05, 0x00, 0x00};
  for (int row = 0; row < 8; row++) {
    int y = (row < 4 ? 7 : 9) + row;
    ppu(0x2042 + 32 * y);
    for (int col = 0; col < 26; col++) {
      u8 pair = parts[row * 13 + (col >> 1)], mask = (pair >> ((col & 1) * 4)) & 15;
      missing_bricks[y * 13 + (col >> 1)] = ~pair;
      if (mask)
        board[(y >> 1) * 13 + (col >> 1)] |= 16 | quadrant(col * 8, y * 8);
      put(mask ? 224 + mask : 0);
    }
  }
}
void notice(u8 first, u8 n, u8 x, u8 y) {
  for (int i = 0; i < n; i++)
    sprite(x + 8 * i, y, first + i, 3);
}
void quad(u8 x, u8 y, u8 tile, u8 attr, u8 flip = 0) {
  for (int i = 0; i < 2; i++) {
    u8 xx = x + 8 * i;
    bool behind = has_trees && terrain(xx + 4, y + 4) == TREES;
    sprite(xx, y, tile ^ ((i ^ !!flip) * 128), attr | flip | (behind ? 32 : 0));
  }
  used_sprites = used_sprites < 248 ? used_sprites + 8 : 252;
}
void draw_bonus() { quad(bonus_x, bonus_y, bonus_points ? 186 : 132 + 4 * bonus, 2); }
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
    if (tanks[i].shield || (shield_sprites & slot_bits[i])) {
      shield_sprites |= slot_bits[i];
      remember(tanks[i], 0x2b | ((combat_frame & 2) << 1), 2);
    }
  }
}
void render_tanks() {
  constexpr u8 armor[] = {2, 0, 0, 1, 2, 1, 2, 2};
  constexpr u8 blast[] = {0xfb, 0xef, 0xdf, 0xfb, 0xf7, 0xf3};
  for (int i = 0; i < 8; i++) {
    const Tank &t = tanks[i];
    int x = t.x, y = t.y, n = t.alive;
    if (!n)
      continue;
    last_drawn = i;
    if (n >= DYING) {
      bool points = i >= 2 && t.kind != 4 && n < 39;
      bool large = n >= 42 && n < 48;
      if (large) {
        for (int q = 0; q < 4; q++)
          quad(x - 8 + 16 * (q & 1), y - 8 + 16 * (q >> 1), (n < 45 ? 138 : 154) + q * 4, 3);
      } else
        quad(x, y, points ? 170 + 4 * t.kind : (i >= 2 && n < 39 ? 160 : 160 + (n & 4)), 3);
      remember(t, n < 39 ? (points ? 0xbb + t.kind * 4 : 0xf3) : blast[(n - 39) / 3], 3,
               large ? 32 : 24);
    } else if (n > ACTIVE) {
      int d = (29 - n) % 14 - 7;
      quad(x, y, 168 + 4 * ((d < 0 ? -d : d) / 2), 3);
      n = (n >= 16 ? n - 14 : n) - 8;
      remember(t, 0xa3 | (((n < 0 ? -n : n) * 2) & 12), 3);
    } else {
      int kind = i < 2 ? t.stars : 4 + t.kind;
      u8 color = i < 2       ? i
                 : t.carrier ? (combat_frame & 8 ? 3 : 2)
                 : t.hp < 2  ? 2
                             : armor[(combat_frame & 1) * 4 + t.hp - 1];
      if (i >= 2 || !t.stun || !(combat_frame & 8)) {
        quad(x, y, poses[4 * kind + t.dir] | tread[i], color, t.dir & 2 ? 192 : 0);
        if (i < 2 && (shield_sprites & slot_bits[i]))
          quad(x, y, 184 + 2 * (combat_frame & 2), 2);
      }
      remember(t, (kind << 5) | (((-t.dir) & 3) << 3) | (tread[i] >> 1) | 2, color);
    }
  }
}
void draw_shots() {
  constexpr u8 tile[] = {0, 2, 4, 2};
  for (int i = 0; i < 10; i++) {
    Shot &s = shots[i];
    u8 b = shot_blast[i];
    if (s.active)
      sprite(s.x - 3, s.y - 3, tile[s.dir], s.dir == 3 ? 66 : 2);
    else if (b)
      sprite(s.x - 2, s.y - 2, b < 4 ? 55 : b < 7 ? 53 : 6, 3);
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
      auto tile = tiles[sy < 240 ? v.table[(sy >> 3) * 32 + col] : 0];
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
      auto tile = tiles[256 + (s[1] & 1) * 256 + (s[1] & 254) + (row >> 3)];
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
