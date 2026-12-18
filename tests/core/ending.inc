// Inject the same base hit into a running match for each of the five
// accepted ending paths. All later events are observed from the core.
void ending_case(const char *route) {
  game_reset();
  bool pair = !strncmp(route, "coop", 4), second = !strcmp(route, "coop-stage18");
  int over = -1, title_at = -1, score_ink = -1, word_ink = -1, last_mode = -1;
  auto score = [](u32 &dest, u8 *digits, u32 v) {
    dest = v;
    for (int k = 6; k >= 0; k--) {
      digits[k] = v % 10;
      v /= 10;
    }
  };
  for (int f = 0; f < 2400; f++) {
    bool skip = !strcmp(route, "skip-over") && over > 0 && f == over + 35;
    if (f == 710) {
      REQUIRE(mode == FIELD && players == (pair ? 2 : 1));
      for (auto &t : tanks)
        t.alive = 0;
      memset(shots, 0, sizeof shots);
      memset(shot_blast, 0, sizeof shot_blast);
      constexpr u8 solo[] = {8, 3, 2, 6}, coop[] = {1, 1, 4, 3, 1, 2, 2, 1};
      memset(kills, 0, sizeof kills);
      if (!pair)
        memcpy(kills, solo, 4);
      if (!strcmp(route, "record"))
        score(scores[0], score_digits[0], 185900);
      if (pair) {
        stage = second ? 17 : 41;
        if (second)
          memcpy(kills, coop, 8);
        score(scores[0], score_digits[0], second ? 40400 : 15000);
        score(scores[1], score_digits[1], second ? 68100 : 45800);
        score(high_score, high_digits, second ? 20000 : 68100);
      }
      spawned = 20;
      defeated = 0;
      freeze = 4096;
      lives[0] = 3;
      lives[1] = pair ? 3 : 0;
      tanks[0].x = 64;
      tanks[0].y = 144;
      tanks[0].alive = 1;
      tanks[0].shield = 0;
      shots[0] = {102, 198, 2, 1};
      shot_fast[0] = 0;
      printf("%d,shot,,\n", f);
    }
    if (skip)
      printf("%d,start,,\n", f);
    game_step(skip || (f >= 330 && f < 335) || (f >= 420 && f < 425) ? 8
              : pair && f >= 300 && f < 305                          ? 4
                                                                     : 0,
              0);
    if (f < 710)
      continue;
    if (over > 0 && f <= over + 125) {
      for (int i = 0; i < event_count; i++) {
        auto e = events[i];
        if (e.reg < 12 && e.reg % 4 != 1)
          printf("%d,apu-%x,%d,%d\n", f, 0x4000 + e.reg, e.value, e.cycle);
      }
    }
    if (phase == ShowPage && !elapsed) {
      if (page_mode == OVER)
        printf("%d,tally,,\n", f);
      if (page_mode == GAME_OVER_PAGE)
        printf("%d,game-over,,\n", f);
      if (page_mode == TITLE) {
        printf("%d,title,,\n", f);
        title_at = f;
      }
    }
    constexpr int cues[] = {11, 7, 10, 19, 24, 25, 26, 27};
    for (int k : cues)
      if (audio_commands[k] == 1) {
        printf("%d,cue-%d,,\n", f, k);
        if (k == 24)
          over = f;
      }
    if (mode != last_mode) {
      printf("%d,mode,%d,\n", f + 1, mode);
      last_mode = mode;
    }
    if (mode == OVER && f + 1 > 1026) {
      auto image = game_framebuffer(0);
      int count = 0;
      for (int y = 184; y <= 191; y++)
        for (int x = 104; x <= 111; x++) {
          auto p = image[256 * y + x];
          if ((p & 255) > 90 && ((p >> 8) & 255) > 90 && ((p >> 16) & 255) > 90)
            count++;
        }
      if (count != score_ink)
        printf("%d,score-total-ink,%d,\n", f + 1, score_ink = count);
    }
    if (over > 0 && f + 1 <= over + 125) {
      auto image = game_framebuffer(0);
      int count = 0;
      for (int y = 72; y <= 151; y += 2)
        for (int x = 60; x <= 195; x += 2) {
          auto p = image[256 * y + x];
          int r = p & 255, g = (p >> 8) & 255, b = (p >> 16) & 255;
          if (r > 40 && r > g * 1.16 && r > b * 1.35)
            count++;
        }
      if (count != word_ink)
        printf("%d,word-ink,%d,\n", f + 1, word_ink = count);
    }
    if (title_at > 0 && f + 1 == title_at + 20) {
      if (pair)
        printf("%d,two-player-title,%u/%u/%u,\n", f + 1, scores[0], high_score, scores[1]);
      return;
    }
  }
  REQUIRE(false);
}
