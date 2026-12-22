// Each cue owns its playhead even while a higher-priority cue owns its voice.
struct Sequencer {
  u16 pos[28];
  u8 left[28], trigger[28], paused;
} music;
bool playing(int cue) { return audio_commands[cue] == 1 || music.pos[cue] != 0; }
struct Voice {
  u8 control, sweep, level, divider, length, linear, phase, sweep_clock, reload;
  u16 period, noise;
  u32 timer;
};
struct Synth {
  Voice voices[4];
  u32 remainder, quarter, half;
  int32_t low, dc;
} synth;
u32 sample_rate = 48000, sample_count;
float pcm[1600];
struct Write {
  u16 cycle;
  u8 reg, value;
};
Write events[16];
int event_count;
void sequence(int start) {
  constexpr u16 bank[] = {0xee2c, 0xed36, 0xed5d, 0xed88, 0xee9f, 0xeeae, 0xee19,
                          0xedb3, 0xedd5, 0xee48, 0xee03, 0xedf4, 0xee5e, 0xee56,
                          0xee67, 0xee12, 0xee95, 0xee8c, 0xee82, 0xee73, 0xee7a,
                          0xeec1, 0xeedf, 0xef0a, 0xef3c, 0xef4f, 0xef62, 0xee3a};
  event_count = 0;
  if (audio_clear) {
    memset(audio_commands, 0, 28);
    memset(music.pos, 0, sizeof music.pos);
    music.paused = audio_clear = 0;
    start += 427;
  }
  if (!audio_paused && music.paused) {
    memset(music.trigger, 1, 28);
    music.pos[0] = 0;
    start += 316;
  }
  int count = audio_paused ? 1 : 28;
  music.paused = audio_paused;
  sound_channels = 0;
  for (int i = 0; i < count; i++) {
    int channel = channels[i], bit = 1 << channel;
    if (audio_commands[i] == 2) {
      start += 17;
      continue;
    }
    if (!music.pos[i]) {
      start += 23;
      continue;
    }
    if (sound_channels & bit) {
      start += 36;
      continue;
    }
    sound_channels |= bit;
    if (!music.trigger[i]) {
      start += 48;
      continue;
    }
    music.trigger[i] = 0;
    auto note = notes[music.pos[i]];
    for (int k = 0; k < 4; k++)
      events[event_count++] = {u16(start + 86 + 9 * k + (k >= 2)), u8(channel * 4 + k),
                               note[1 + k]};
    start += 128;
  }
  for (int i = 0; i < 4; i++) {
    if (sound_channels & (1 << i)) {
      start += 17;
      continue;
    }
    events[event_count++] = {u16(start + 22), u8(i * 4), u8(i == 2 ? 0 : 16)};
    start += 29;
  }
  sound_work[0] = 3;
  for (int i = 0; i < count; i++) {
    u16 &pos = music.pos[i];
    if (audio_commands[i]) {
      pos = audio_commands[i] == 1 ? offsets[i] : 0;
      audio_commands[i] = 0;
      if (!pos)
        continue;
    } else {
      if (!pos || --music.left[i])
        continue;
      ++pos;
    }
    sound_source[0] = bank[i];
    sound_source[1] = bank[i] >> 8;
    for (;;) {
      auto note = notes[pos];
      int op = note[0];
      if (!op) {
        pos = note[1] | (note[2] << 8);
        if (pos)
          continue;
        sound_work[0] = 10;
        sound_work[1] = 236;
        break;
      }
      if (op >= 120) {
        if (op == 120)
          memset(sound_loops, 0, 3);
        else if (op < 124)
          ++sound_loops[op - 121];
        else
          sound_loops[op - 124] = 0;
        ++pos;
        continue;
      }
      music.left[i] = op;
      if (note[5]) {
        sound_work[0] = note[4] & 7;
        sound_work[1] = note[3];
        music.trigger[i] = 1;
      }
      break;
    }
  }
}
void configure(Write e) {
  constexpr u8 lengths[] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                            12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
  int c = e.reg >> 2;
  Voice &v = synth.voices[c];
  switch (e.reg & 3) {
  case 0:
    v.control = e.value;
    break;
  case 1:
    v.sweep = e.value;
    v.sweep_clock = (v.sweep >> 4) & 7;
    break;
  case 2:
    v.period = (v.period & 0x700) | e.value;
    break;
  case 3:
    v.period = (v.period & 255) | ((e.value & 7) << 8);
    v.length = lengths[e.value >> 3];
    if (c < 2)
      v.phase = 0;
    v.reload = 1;
    break;
  }
}
void envelope() {
  for (int c = 0; c < 4; c++) {
    Voice &v = synth.voices[c];
    bool hold = v.control & (c == 2 ? 128 : 32);
    if (c == 2) {
      if (v.reload)
        v.linear = v.control & 127;
      else if (v.linear)
        --v.linear;
      if (!hold)
        v.reload = 0;
    } else {
      if (v.reload) {
        v.level = 15;
        v.divider = v.control & 15;
        v.reload = 0;
      } else if (v.divider)
        --v.divider;
      else {
        v.divider = v.control & 15;
        if (v.level || hold)
          v.level = (v.level - 1) & 15;
      }
    }
    if (synth.half) {
      if (!hold && v.length)
        --v.length;
      if (c < 2 && (v.sweep & 128) && (v.sweep & 7)) {
        if (v.sweep_clock)
          --v.sweep_clock;
        else {
          v.sweep_clock = (v.sweep >> 4) & 7;
          int change = v.period >> (v.sweep & 7);
          int next = v.period + ((v.sweep & 8) ? -change - (c == 0) : change);
          if (v.period >= 8 && unsigned(next) <= 2047)
            v.period = next;
        }
      }
    }
  }
  synth.half ^= 1;
}
int mix(int clocks) {
  constexpr int periods[] = {4,   8,   16,  32,  64,  96,   128,  160,
                             202, 254, 380, 508, 762, 1016, 2034, 4068};
  constexpr u8 duty[] = {2, 6, 30, 249};
  int pulse = 0, triangle = 0, noise = 0;
  for (int c = 0; c < 4; c++) {
    Voice &v = synth.voices[c];
    if (!v.length)
      continue;
    if (c == 2 && (!v.linear || v.period < 2))
      continue;
    int period = c == 3 ? periods[v.period & 15] : (v.period + 1) * (c == 2 ? 1 : 2);
    if (c < 2 && v.period < 8)
      continue;
    v.timer += clocks;
    while (v.timer >= unsigned(period)) {
      v.timer -= period;
      if (c == 3) {
        int bit = (v.noise ^ (v.noise >> (v.period & 128 ? 6 : 1))) & 1;
        v.noise = (v.noise >> 1) | (bit << 14);
      } else
        ++v.phase;
    }
    int volume = (v.control & 16) ? v.control & 15 : v.level;
    if (c < 2) {
      if (duty[v.control >> 6] & (1 << (v.phase & 7)))
        pulse += volume;
    } else if (c == 2)
      triangle = (v.phase & 16) ? v.phase & 15 : 15 - (v.phase & 15);
    else if (!(v.noise & 1))
      noise = volume;
  }
  int raw = pulse * 272 + triangle * 400 + noise * 272;
  synth.dc += (raw * 256 - synth.dc) / 128;
  synth.low += (raw * 256 - synth.dc - synth.low) / 2;
  return synth.low;
}
void audio_tick(int start) {
  sequence(start);
  // One field is 59,561 half cycles. Accumulate the exact fractional
  // sample rate across boundaries, including after a checkpoint restore.
  uint64_t total = uint64_t(sample_rate) * 655171 + synth.remainder;
  sample_count = total / 39375000;
  synth.remainder = total % 39375000;
  int last = 0, next = 0;
  for (u32 i = 0; i < sample_count; i++) {
    int cycle = (i + 1) * 29781 / sample_count;
    while (next < event_count && events[next].cycle <= cycle)
      configure(events[next++]);
    synth.quarter += (cycle - last) * 2;
    if (synth.quarter >= 14915) {
      synth.quarter -= 14915;
      envelope();
    }
    pcm[i] = mix(cycle - last) * (1.0f / (256 * 24576));
    last = cycle;
  }
}
