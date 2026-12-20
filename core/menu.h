#pragma once
#include <stdint.h>

enum Page {
  ClosedMenu,
  System,
  Save,
  Load,
  Confirm,
  Settings,
  Screen,
  Wallpaper,
  Controller,
  Credits
};
enum Key { Query, Toggle, Back, Up, Down, Left, Right, Choose, Lock, Home, End, Close };
enum Action { None, WriteCard, ReadCard, ToggleLock, Reset, Resize, SetWall, PictureMode };
enum Controls { Keyboard, Gamepad, Nintendo };
extern "C" {
// Return action. State packs page, focus, system button and slot as nibbles.
int game_menu(int key, int occupied, int locked);
int menu_state();
const float *menu_layout(int display, int picture, int wall, int occupied, int locked, float aspect,
                         int controls);
}
