// Little-endian, pointer-free snapshots. Encode fields explicitly so ARM
// alignment, host padding and WebAssembly layout never enter the file.
struct Snapshot {
  u8 data[6144];
};
struct Codec {
  u8 *data;
  bool read;
  u32 pos = 0;
  void field(u8 &v) {
    if (pos >= sizeof(Snapshot))
      __builtin_trap();
    if (read)
      v = data[pos];
    else
      data[pos] = v;
    ++pos;
  }
  template <class T> void field(T &v) {
    if (read)
      v = 0;
    for (unsigned i = 0; i < sizeof(T); i++) {
      u8 b = u32(v) >> (8 * i);
      field(b);
      if (read)
        v = T(u32(v) | (u32(b) << (8 * i)));
    }
  }
  template <class T, int N> void field(T (&a)[N]) {
    for (auto &v : a)
      field(v);
  }
  template <class... T> void fields(T &...args) { (field(args), ...); }
  void picture(Picture &p) { fields(p.table, p.colors, p.sprites, p.scroll, p.blank); }
  u32 transfer() {
    fields(audio_commands, audio_clear, audio_paused);
    fields(pads, dirty_count, dirty_high, dirty_low, dirty_tile);
    fields(tread, video_clock);
    fields(board);
    fields(design, lives, kills);
    fields(press);
    fields(scores, high_score);
    fields(score_digits);
    fields(high_digits);
    fields(missing_bricks);
    fields(freeze, fortify, battle_ticks);
    fields(settling, base_state, tally_row, counted, totals, tally_frame);
    fields(rng, rng_index, combat_frame, clock_high);
    fields(sprite_phase);
    fields(clock_origin, demo, message_timer, message_side, message_pos);
    fields(title_scroll);
    fields(actor_slot, contact_target, title_players, secret_keys, secret_frame);
    fields(impact_slot, random_phase, target_x, target_y);
    fields(last_drawn, draw_x, draw_y, draw_tile, draw_palette, pointer_row);
    fields(end_sprite_x, end_sprite_y);
    fields(field_low, field_high);
    fields(next_x, next_y, probe_dx, probe_dy);
    fields(collision_y, collision_x);
    fields(shot_fast, shot_blast);
    fields(sound_loops, probe_shot, empty_spawn_bytes, respawn_slot, tally_armor);
    fields(has_trees, shell_probe_x, shell_probe_y, shield_sprites);
    fields(group_left, group_index, player_flags);
    fields(sound_source, sound_work, sound_channels);
    fields(seen_active, seen_tanks);
    fields(hud_row);
    fields(seen_shots_lo, seen_shots_hi);
    fields(field_ptr);
    fields(mode, page_mode, selection, stage);
    fields(players);
    fields(spawned, defeated, spawn_clock);
    fields(frame, used_sprites);
    fields(cursor_x, cursor_y, brush, editor_visits);
    fields(bonus_x, bonus_y, bonus, bonus_points);
    fields(bonus_code, bonus_player);
    fields(hud_dirty, editor_painted, repeat_delay, motor);
    fields(next_life);
    fields(phase, elapsed, delay, going_next, demo_wait, pending, held, input, OAM);
    fields(ticks);
    for (auto &t : tanks)
      fields(t.x, t.y, t.dir, t.alive, t.hp, t.kind, t.decision, t.stars, t.slide, t.stun,
             t.carrier, t.shield);
    for (auto &s : shots)
      fields(s.x, s.y, s.dir, s.active);
    picture(screen);
    picture(visible);
    picture(outgoing);
    fields(music.pos, music.left, music.trigger, music.paused);
    for (auto &v : synth.voices)
      fields(v.control, v.sweep, v.level, v.divider, v.length, v.linear, v.phase, v.sweep_clock,
             v.reload, v.period, v.noise, v.timer);
    fields(synth.remainder, synth.quarter, synth.half, synth.low, synth.dc);
    return pos;
  }
};
Snapshot history[16], scratch, backup;
u32 bytes, head, depth;
u32 hash(const u8 *data, u32 length) {
  u32 h = 2166136261u;
  for (u32 i = 0; i < length; i++)
    h = (h ^ data[i]) * 16777619;
  return h;
}
void save(Snapshot &s) {
  auto data = s.data;
  data[0] = 'B';
  data[1] = 'C';
  data[2] = 3;
  data[3] = 0;
  Codec codec{data, false, 4};
  u32 count = codec.transfer(), check = hash(data, count);
  codec.field(check);
  bytes = codec.pos;
}
void restore(const Snapshot &s) { Codec{const_cast<u8 *>(s.data), true, 4}.transfer(); }
bool valid() {
  if (synth.remainder >= 39375000 || screen.scroll > 240 || outgoing.scroll > 240 ||
      visible.scroll > 240)
    return false;
  if ((base_state != BASE_INTACT && base_state > BASE_EXPLOSION) || settling > 1 ||
      message_side > 2 || message_timer > 17 || freeze > 10 || fortify > 20)
    return false;
  if (mode > RECORD_PAGE || phase > Credits || players > 2 || title_players > 2 ||
      (phase == Credits && (mode != TITLE || secret_frame > 886)) || stage >= 70 || selection > 2 ||
      dirty_count > 32 || last_drawn >= 8 || bonus > 6 || tally_row > 6 || group_index > 3 ||
      cursor_x > 12 || cursor_y > 12 || brush >= 14)
    return false;
  for (auto &t : tanks)
    if (t.dir > 3 || t.stars > 3 || t.kind > 4 || t.hp > 4 || t.shield > 10 || t.decision > 6 || t.x > 192 ||
        t.y > 192 || t.alive > 56 || (t.alive == 1 && t.kind == 4))
      return false;
  for (auto &s : shots)
    if (s.dir > 3)
      return false;
  for (auto p : music.pos)
    if (p >= sizeof(notes) / sizeof(*notes) || (p && !notes[p][0]))
      return false;
  for (auto &v : synth.voices)
    if (v.timer > 4096 || v.period > 2047)
      return false;
  for (auto c : board)
    if (c >= 112)
      return false;
  for (auto c : design)
    if (c >= 112)
      return false;
  return true;
}
}
extern "C" {
void game_reset() {
  memset(&scratch, 0, sizeof scratch);
  restore(scratch);
  head = depth = sample_count = 0;
  for (int i = 1; i < 8; i += 2)
    field_low[i] = field_high[i] = 255;
  bonus_player = target_x = rng = 255;
  clock_origin = 20;
  base_state = BASE_INTACT;
  high_score = 20000;
  high_digits[2] = 2;
  high_digits[7] = 255;
  memcpy(screen.colors, palettes, 32);
  screen.blank = 1;
  hide_sprites();
  memset(screen.sprites, 255, 256);
  visible = screen;
  memset(sound_source, 255, 2);
  memset(sound_loops, 255, 3);
  synth.voices[3].noise = 1;
  save(scratch);
}
void game_init(u32 rate) {
  sample_rate = (rate >= 8000 && rate <= 96000) ? rate : 48000;
  game_reset();
}
void game_step(u8 one, u8 two) {
  visible = ((phase == ShowPage || phase == DemoIntro) && elapsed == 0) ? outgoing : screen;
  for (int i = 0; i < 2; i++) {
    u8 bits = input_bits(input[i]);
    pending[i] |= bits & ~held[i];
    held[i] = bits;
  }
  input[0] = one;
  input[1] = two;
  video_clock = ticks - 2;
  // D43C runs on every display field, even when the battle script is paused.
  if (phase == Running && (mode == FIELD || mode == PAUSE)) {
    combat_frame = video_clock - clock_origin;
    if (!(combat_frame & 63))
      ++clock_high;
  }
  if (demo_wait) {
    demo_wait = 0;
    audio_tick(510);
    ++ticks;
    return;
  }
  // Timing in original clock cycles relative to the start of this field.
  // An unpresented field skips the sprite and background transfer cost.
  bool transferring = !(phase == ShowPage && elapsed > 0 && elapsed + 1 < delay);
  int start = (transferring ? 1123 : 532) + dirty_count * 37;
  for (int i = 0; i < dirty_count; i++) {
    ppu(dirty_high[i] * 256 + dirty_low[i]);
    put(dirty_tile[i]);
  }
  dirty_count = empty_spawn_bytes = 0;
  screen.scroll = title_scroll;
  memcpy(screen.sprites, OAM, 256);
  audio_tick(start);
  advance();
  ++ticks;
  if (ticks % 60 == 0) {
    save(history[head]);
    head = (head + 1) % 16;
    if (depth < 16)
      ++depth;
  }
}
u32 game_frame() { return ticks; }
int game_active() {
  if (mode == TITLE || demo)
    return 0;
  // Construction always uses port one, even after the two-player demo.
  return mode == EDIT ? 1 : players;
}
const u32 *game_framebuffer(int scanlines) {
  render(visible, scanlines != 0);
  return pixels;
}
const float *game_audio_read() { return pcm; }
u32 game_audio_count() { return sample_count; }
u8 *game_save() {
  save(scratch);
  return scratch.data;
}
u32 game_save_size() { return bytes; }
int game_load(const u8 *data, u32 size) {
  if (!data || size != bytes || size < 8 || data[0] != 'B' || data[1] != 'C' || data[2] != 3 ||
      data[3])
    return 0;
  u32 check;
  Codec{const_cast<u8 *>(data), true, size - 4}.field(check);
  if (check != hash(data, size - 4))
    return 0;
  save(backup);
  Codec{const_cast<u8 *>(data), true, 4}.transfer();
  if (!valid()) {
    restore(backup);
    return 0;
  }
  depth = head = sample_count = 0;
  return 1;
}
int game_rewind() {
  if (depth < 2)
    return 0;
  head = (head + 15) % 16;
  --depth;
  restore(history[(head + 15) % 16]);
  sample_count = 0;
  return 1;
}
}
