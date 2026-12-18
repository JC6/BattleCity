// The random stream samples match state in a fixed order. Keep the original
// logical positions independent of host layout and pointer width.
u8 entropy(u8 a) {
  u8 cold = a & 1 ? 255 : 0, i = a & 7;
  if (a >= 0xf0)
    return audio_entropy(a);
  if (a >= 0xe0)
    return a >= 0xe8 ? field_high[i] : field_low[i];
  if (a >= 0xb8) {
    if (a >= 0xcc && a < 0xd6)
      return shell_flag(a - 0xcc);
    i = (a - 0xb8) % 10;
    if (!((seen_shots_lo | (seen_shots_hi << 8)) & (1 << i)))
      return cold;
    if (a >= 0xd6)
      return shot_fast[i];
    return (a < 0xc2 ? shots[i].x : shots[i].y) + 18;
  }
  if (a >= 0x90) {
    if (a >= 0xa0 && a < 0xa8)
      return flag_byte(i);
    if (!(seen_tanks & slot_bits[i]))
      return cold;
    if (a < 0xa0)
      return (a < 0x98 ? tanks[i].x : tanks[i].y) + 24;
    if (a < 0xb0)
      return type_byte(i);
    return seen_active & slot_bits[i] ? tread[i] >> 1 : cold;
  }
  if (a >= 0x3d && a < 0x45)
    return high_digits[a - 0x3d];
  return entropy_byte(a);
}
u8 random8() {
  u8 v = entropy(++rng_index);
  unsigned n = u8(rng * 7) + clock_high;
  return rng = n + (n >> 8) + v;
}
u8 terrain(u8 x, u8 y) {
  if (x >= 208 || y >= 208)
    return EMPTY;
  u8 cell = board[block(x, y)];
  return cell & quadrant(x, y) ? cell >> 4 : 0;
}
constexpr int dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
u32 occupied[26];
void snapshot_occupancy() {
  memset(occupied, 0, sizeof occupied);
  for (int i = 7; i >= 0; i--) {
    Tank &t = tanks[i];
    if (t.alive != ACTIVE)
      continue;
    int x = t.x, y = t.y;
    pointer_row = ((y + 16) & 56) * 4;
    field_low[i] = pointer_row | ((x + 16) >> 3);
    field_high[i] = ((y + 16) >> 6) | ((x & 7) ? 0 : 128) | ((y & 7) ? 0 : 64);
    unsigned cx = (x + 8) >> 3, cy = (y + 8) >> 3;
    occupied[cy] |= 1u << cx;
    if (!(y & 7))
      occupied[cy - 1] |= 1u << cx;
    if (!(x & 7))
      occupied[cy] |= 1u << (cx - 1);
  }
}
bool blocked(u8 x, u8 y) {
  pointer_row = ((y + 16) & 56) * 4;
  field_ptr = 0x400 + (u8(y + 16) >> 3) * 32 + (u8(x + 16) >> 3);
  if (x >= 208 || y >= 208 || (occupied[y >> 3] & (1u << (x >> 3))))
    return true;
  u8 tile = terrain(x, y);
  return tile == BRICK || tile == STEEL || tile == BASE || tile == WATER;
}
u8 move_tank(u8 i, u8 d) {
  Tank &t = tanks[i];
  if ((t.dir ^ d) & 1) {
    t.x = (t.x + 4) & 248;
    t.y = (t.y + 4) & 248;
  }
  t.dir = d;
  probe_dx = 8 * dx[d];
  probe_dy = 8 * dy[d];
  u8 x = t.x + dx[d], y = t.y + dy[d];
  next_x = x + 24;
  next_y = y + 24;
  u8 edge = (d == 1 || d == 2) ? 15 : 0;
  bool ok = !blocked(x + edge, y + edge) &&
            !blocked(x + (d < 2 ? 15 : 0), y + ((d == 2 || d == 3) ? 15 : 0));
  if (ok) {
    t.x = x;
    t.y = y;
  }
  if (ok || i < 2)
    tread[i] ^= 8;
  return ok;
}
void move_actors() {
  shield_sprites = 0;
  for (int i = 7; i >= 0; i--) {
    Tank &t = tanks[i];
    if (!t.alive)
      continue;
    actor_slot = i;
    if (t.alive != ACTIVE) {
      advance_effect(i);
      continue;
    }
    if (t.shield) {
      --t.shield;
      if (i < 2)
        shield_sprites |= slot_bits[i];
      else if (t.shield)
        continue;
    }
    if (i < 2)
      drive_player(i);
    else if (!freeze && (t.kind == 1 || ((combat_frame ^ i) & 1)))
      enemy(i);
  }
}
void fire(u8 i) {
  Tank &t = tanks[i];
  if (shots[i].active || shot_blast[i]) {
    if (i >= 2 || t.stars < 2 || shots[i + 8].active || shot_blast[i + 8])
      return;
    shots[i + 8] = shots[i];
    shot_fast[i + 8] = shot_fast[i];
    shot_blast[i + 8] = shot_blast[i];
    shot_blast[i] = 0;
    seen_shots_hi |= slot_bits[i];
  }
  seen_shots_lo |= slot_bits[i];
  shots[i] = {u8(t.x + 6 + 8 * dx[t.dir]), u8(t.y + 6 + 8 * dy[t.dir]), t.dir, 1};
  if (i < 2) {
    PLAY_CUE(SHOT_SOUND);
    shot_fast[i] = t.stars == 3 ? 3 : t.stars != 0;
  } else
    shot_fast[i] = t.kind == 2;
}
void shoot_players() {
  for (int i = players - 1; i >= 0; i--)
    if (tanks[i].alive == ACTIVE && (press[i] & FIRE))
      fire(i);
}
void enemy_fire_rolls() {
  for (int i = 7; i >= 2; i--)
    if (tanks[i].alive == ACTIVE && !(random8() & 31))
      fire(i);
}
void advance_shots() {
  for (int i = 9; i >= 0; i--) {
    Shot &s = shots[i];
    if (!s.active) {
      if (shot_blast[i])
        --shot_blast[i];
      continue;
    }
    int speed = shot_fast[i] ? 4 : 2;
    s.x += dx[s.dir] * speed;
    s.y += dy[s.dir] * speed;
  }
}
u8 wall_cell(u8 x, u8 y, bool horizontal, bool power) {
  if (x >= 208 || y >= 208)
    return STEEL;
  u8 type = terrain(x, y);
  if (type == BASE)
    return BASE;
  if (type == STEEL && !power)
    return STEEL;
  if (type != BRICK && type != STEEL)
    return 0;
  u8 parts = 0;
  if (type == BRICK) {
    u8 mask = 15 ^ ((missing_bricks[(y >> 3) * 13 + (x >> 4)] >> ((x & 8) >> 1)) & 15);
    if (!(mask & slot_bits[((y & 4) >> 1) + ((x & 4) >> 2)]))
      return 0;
    if (!power)
      parts = mask & (horizontal ? (x & 4 ? 5 : 10) : (y & 4 ? 3 : 12));
  }
  if (parts)
    set_brick_parts(x, y, parts);
  else
    board[block(x, y)] &= ~quadrant(x, y);
  enqueue(0x2042 + 32 * (y >> 3) + (x >> 3), parts ? 224 + parts : 0);
  return BRICK;
}
u8 shell_impact(u8 i) {
  probe_shot = i;
  Shot &s = shots[i];
  bool h = s.dir & 1, power = shot_fast[i] & 2;
  u8 x = s.x + 2, y = s.y + 2;
  auto test = [&]() {
    u8 type = wall_cell(x, y, h, power);
    if (type == BRICK && (power || i < 2))
      PLAY_CUE(BRICK_HIT);
    if (type == STEEL && i < 2)
      PLAY_CUE(WALL_HIT);
    return type;
  };
  u8 a = test();
  if (h)
    --y;
  else
    --x;
  u8 b = test();
  if (b == BRICK && !power) {
    if (h)
      y -= 4;
    else
      x -= 4;
  }
  shell_probe_x = x + 16;
  shell_probe_y = y + 16;
  return a > b ? a : b;
}
void resolve_shots() {
  probe_shot = 255;
  shell_probe_x = draw_x;
  shell_probe_y = draw_y - 8;
  for (int i = 9; i >= 0; i--)
    if (shots[i].active)
      projectile(i);
  constexpr u8 order[] = {0, 1, 8, 9, 2, 3, 4, 5, 6, 7};
  for (int k = 3; k >= 0; k--) {
    int i = order[k];
    Shot &p = shots[i];
    if (!p.active)
      continue;
    for (int j = 9; j >= 0; j--) {
      Shot &q = shots[j];
      if (q.active && ((j ^ i) & 7) && u8(p.x + 5 - q.x) < 11 && u8(p.y + 5 - q.y) < 11)
        p.active = q.active = 0;
    }
    pointer_row = 0;
  }
  for (int k = 9; k >= 0; k--) {
    contact_target = k & 7;
    Tank &t = tanks[contact_target];
    if (t.alive != ACTIVE)
      continue;
    for (int j = k >= 8 ? 9 : 3; j >= (k >= 8 ? 4 : 0); j--) {
      int i = order[j];
      Shot &s = shots[i];
      if (!s.active || (k < 2 && !((i ^ k) & 1)))
        continue;
      if (u8(t.x + 15 - s.x) < 19 && u8(t.y + 15 - s.y) < 19 && strike_tank(i))
        break;
    }
  }
}
