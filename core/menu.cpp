#include "menu.h"
namespace {
struct Row {
  int page, index;
};
Row stack[4];
int depth;
constexpr int counts[] = {0, 5, 4, 4, 2, 5, 7, 5, 1, 1};
void push(int p) { stack[++depth] = {p, 0}; }

// Fixed 1280x720 design grid. Each draw command has a kind, destination,
// and four arguments. Both hosts rasterize the same list with their native canvas.
float commands[1 + 9 * 64];
int count;
void draw(int kind, float x, float y, float w, float h, float a = 0, float b = 0, float c = 0,
          float d = 0) {
  float *out = commands + 1 + 9 * count++;
  out[0] = kind;
  out[1] = x;
  out[2] = y;
  out[3] = w;
  out[4] = h;
  out[5] = a;
  out[6] = b;
  out[7] = c;
  out[8] = d;
}
void sprite(float u, float v, float w, float h, float x, float y) {
  draw(1, x, y, w, h, u, v, w, h);
}
void box(float x, float y, float w, float h, int color = 0, int radius = 0) {
  draw(2, x, y, w, h, color, radius);
}
void focus(float x, float y, float w, float h) {
  for (int i = 0; i < 2; i++)
    for (int j = 0; j < 2; j++)
      sprite(12 + i * 216, 2218 + j * 209, 24, 24, x - 14 + i * (w + 4), y - 14 + j * (h + 4));
}
void label(int id, int x, int y, int size, int arg = 0, int color = 5) {
  draw(3, x, y, size, 0, id, arg, color);
}
void system_page(int page, int index, int occupied, int locked) {
  constexpr int highlight[][6] = {{0, 2128, 340, 82, 470, 98},
                                  {342, 2128, 340, 80, 470, 166},
                                  {266, 2210, 336, 90, 310, 480},
                                  {604, 2210, 336, 90, 646, 480},
                                  {266, 2300, 408, 90, 436, 552}};
  int selected = stack[1].index, slot = depth > 1 ? stack[2].index : 0;
  sprite(0, 0, 1092, 606, 94, 34);
  auto r = highlight[selected];
  sprite(r[0], r[1], r[2], r[3], r[4], r[5]);
  if (selected < 2 && depth > 1)
    sprite(0, 2210, 264, 250, 134 + 250 * slot, 242);
  for (int i = 0; i < 4; ++i) {
    if (!(occupied & (1 << i)))
      continue;
    int x = 160 + (1248 * i + 2) / 5;
    box(x + 8, 268, 122, 22, 1);
    label(0, x + 65, 279, 20, i);
    if (locked & (1 << i)) {
      box(x + 190, 268, 12, 13, 2, 5);
      box(x + 193, 271, 6, 9, 0, 3);
      box(x + 187, 275, 17, 9, 2);
    }
    draw(4, x + 9, 292, 194, 170, i);
  }
  if (page != Confirm)
    return;
  sprite(0, 1702, 640, 216, 320, 240);
  bool used = occupied & (1 << slot);
  if (selected || slot || used) {
    box(326, 252, 628, 62, 3);
    label(selected == 4 ? 1 : selected == 3 ? 2 : used ? 3 : 4, 640, 270, 22, slot + 1);
    if (selected == 4)
      label(5, 640, 292, 22);
  }
  if (index) {
    box(530, 390, 190, 40, 3);
    label(6, 570, 408, 25);
    label(7, 688, 408, 25, 0, 2);
  }
}
void preview(bool wallpaper, int id, float x, float y, bool large, float aspect) {
  if (wallpaper) {
    float w = large ? 284 : 160, h = large ? 162 : 93;
    draw(5, x - w / 2, y - h / 2, w, h, id);
  } else {
    // Fit the host viewport in the preview, then apply its game display mode.
    float h = large ? 144 : 81;
    if (aspect > 16.f / 9)
      h *= (16.f / 9) / aspect;
    float w = h * aspect;
    if (id != 3) {
      float ratio = id == 2 ? 256.f / 224 : 4.f / 3;
      if (id != 1)
        h *= .83f;
      if (w > h * ratio)
        w = h * ratio;
      h = w / ratio;
    }
    draw(6, x - w / 2, y - h / 2, w, h);
  }
}
void settings(int page, int index, int mode, int picture, float aspect) {
  if (page == Settings) {
    sprite(0, 606, 1092, 490, 94, 92);
    if (index < 4)
      focus(136 + 260 * index, 252, 230, 155);
    else
      focus(470, 498, 340, 44);
    return;
  }
  sprite(0, 1096, 1092, 606, 94, 34);
  if (page == Controller) {
    box(144, 110, 992, 500, 4);
    sprite(644, 1860, 452, 42, 414, 46);
    sprite(0, 1918, 704, 210, 288, 234);
    sprite(710, 1918, 320, 96, 480, 482);
    return;
  }
  bool wall = page == Wallpaper;
  if (wall) {
    sprite(644, 1818, 452, 42, 414, 46);
    box(796, 126, 280, 100, 4);
    box(190, 470, 900, 46, 4);
  } else
    for (int i = 0; i < 2; i++) {
      if (picture & (1 << i))
        box(852, 143 + 42 * i, 22, 22, 2, 10);
      if (index == 4 + i)
        focus(800, 145 + 42 * i, 216, 30);
    }
  preview(wall, mode, 640, 219, true, aspect);
  for (int i = 0; i < 4; i++) {
    float x = 218 + 221.44f * i;
    box(x, 357, 180, 106, i == mode ? 6 : 1, 12);
    box(x + 8, 361, 164, 98, 0, 8);
    preview(wall, i, x + 90, 410, false, aspect);
    if (index == i)
      focus(x, 357, 180, 106);
  }
  if (index == counts[page] - 1)
    focus(472, 554, 336, 44);
}
// Label IDs follow runtime/labels.json.
enum Hint {
  Unlock = 8,
  Protect,
  Move,
  Accept,
  Cancel,
  Arrows,
  EnterKey,
  Backspace,
  DeleteKey,
  X,
  Y
};
void keycap(int id, int x, int width) {
  box(x, 682, width, 26, 5, width == 28 ? 13 : 4);
  label(id, x + width / 2, 695, 21, 0, 0);
}
void footer(int page, int index, int occupied, int locked, int controls) {
  bool move = page != Controller;
  bool protect = (page == Save || page == Load) && (occupied & (1 << index));
  bool keyboard = controls == Keyboard;
  int end = keyboard ? (move ? 588 : 424) : (move ? 454 : 324);
  if (protect)
    end += keyboard ? 182 : 136;
  // Extend the original strip before the red end cap, leaving its outline intact.
  draw(1, 0, 662, end, 58, 644, 1702, 12, 58);
  sprite(1098, 1702, 76, 58, end, 662);
  if (keyboard) {
    if (move) {
      keycap(Arrows, 20, 80);
      label(Move, 137, 695, 23);
    }
    int x = move ? 184 : 20;
    keycap(EnterKey, x, 66);
    label(Accept, x + 117, 695, 23);
    keycap(Backspace, x + 184, 118);
    label(Cancel, x + 350, 695, 23);
  } else {
    sprite(644, move ? 1702 : 1760, move ? 454 : 324, 58, 0, 662);
  }
  if (protect) {
    keycap(keyboard               ? DeleteKey
           : controls == Nintendo ? Y
                                  : X,
           end - (keyboard ? 164 : 118), keyboard ? 76 : 28);
    label(locked & (1 << index) ? Unlock : Protect, end - 42, 695, 23);
  }
}
} // namespace
extern "C" int menu_state() {
  return stack[depth].page | (stack[depth].index << 4) | (stack[1].index << 8) |
         (stack[2].index << 12);
}
extern "C" int game_menu(int key, int occupied, int locked) {
  if (key == Close) {
    depth = 0;
    return None;
  }
  if (key == Toggle) {
    if (depth)
      depth = 0;
    else
      push(System);
    return None;
  }
  if (!depth || key == Query)
    return None;
  if (key == Back) {
    --depth;
    return None;
  }
  int page = stack[depth].page, n = counts[page];
  int &i = stack[depth].index;
  if (page == Credits)
    return None;
  if (key == Home)
    i = 0;
  if (key == End)
    i = n - 1;
  if (key == Up || key == Down)
    i = (i + n + (key == Up ? -1 : 1)) % n;
  if (key == Left || key == Right) {
    if (page == System) {
      if (i == 2 || i == 3)
        i = 5 - i;
    } else if (page == Confirm)
      i ^= 1;
    else if (i < 4 && n >= 4)
      i = (i + (key == Left ? 3 : 1)) % 4;
  }
  if (key == Lock && (page == Save || page == Load) && (occupied & (1 << i)))
    return ToggleLock;
  if (key != Choose)
    return None;
  if (page == System)
    push(i == 0 ? Save : i == 1 ? Load : i == 2 ? Settings : Confirm);
  else if (page == Controller ||
           (i == n - 1 && (page == Screen || page == Wallpaper || page == Settings)))
    --depth;
  else if (page == Settings)
    push(Screen + i);
  else if (page == Screen)
    return i < 4 ? Resize : PictureMode;
  else if (page == Wallpaper)
    return SetWall;
  else if (page == Confirm) {
    if (i)
      --depth;
    else
      return stack[1].index ? Reset : WriteCard;
  } else if (page == Save && !(locked & (1 << i)))
    push(Confirm);
  else if (page == Load && (occupied & (1 << i)))
    return ReadCard;
  return None;
}
extern "C" const float *menu_layout(int display, int picture, int wall, int occupied, int locked,
                                    float aspect, int controls) {
  count = 0;
  int page = stack[depth].page, i = stack[depth].index;
  if (page && page != Credits) {
    if (page <= Confirm)
      system_page(page, i, occupied, locked);
    else
      settings(page, i, page == Wallpaper ? wall : display, picture, aspect);
    footer(page, i, occupied, locked, controls);
  }
  commands[0] = count;
  return commands;
}
