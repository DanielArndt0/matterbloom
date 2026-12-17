#pragma once

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace PixelIcons {
namespace Detail {
inline ImU32 mix(ImU32 a, ImU32 b, int amount) {
  ImU32 result = a & IM_COL32_A_MASK;
  for (int shift : {IM_COL32_R_SHIFT, IM_COL32_G_SHIFT, IM_COL32_B_SHIFT}) {
    const int first = static_cast<int>((a >> shift) & 255);
    const int second = static_cast<int>((b >> shift) & 255);
    result |= static_cast<ImU32>(first + (second - first) * amount / 255) << shift;
  }
  return result;
}
struct Sprite {
  unsigned char pixels[16][16]{};
  void point(int x, int y, unsigned char color = 2) {
    if (x >= 0 && y >= 0 && x < 16 && y < 16)
      pixels[y][x] = color;
  }
  void box(int x, int y, int w, int h, unsigned char color = 2) {
    for (int row = y; row < y + h; ++row)
      for (int col = x; col < x + w; ++col)
        point(col, row, color);
  }
  void line(int x, int y, int endX, int endY, unsigned char color = 2) {
    const int dx = std::abs(endX - x), sx = x < endX ? 1 : -1;
    const int dy = -std::abs(endY - y), sy = y < endY ? 1 : -1;
    int error = dx + dy;
    for (;;) {
      point(x, y, color);
      if (x == endX && y == endY)
        break;
      const int doubled = error * 2;
      if (doubled >= dy) {
        error += dy;
        x += sx;
      }
      if (doubled <= dx) {
        error += dx;
        y += sy;
      }
    }
  }
  void render(ImDrawList *draw, ImVec2 origin, float size, ImU32 tint) const {
    if (!draw || size <= 0.0f)
      return;
    const float scale = size >= 16.0f ? std::floor(size / 16.0f) : size / 16.0f;
    origin.x = std::floor(origin.x + (size - scale * 16.0f) * 0.5f);
    origin.y = std::floor(origin.y + (size - scale * 16.0f) * 0.5f);
    const ImU32 colors[] = {0, mix(tint, IM_COL32(8, 13, 28, 255), 175), tint,
                            mix(tint, IM_COL32(255, 255, 238, 255), 150),
                            mix(tint, IM_COL32(8, 13, 28, 255), 80)};
    for (int y = 0; y < 16; ++y) {
      for (int x = 0; x < 16;) {
        const unsigned char color = pixels[y][x];
        const int begin = x++;
        while (x < 16 && pixels[y][x] == color)
          ++x;
        if (color)
          draw->AddRectFilled(ImVec2(origin.x + begin * scale, origin.y + y * scale),
                              ImVec2(origin.x + x * scale, origin.y + (y + 1) * scale),
                              colors[color]);
      }
    }
  }
};
inline void arrow(Sprite &s, int x, int y, int direction = 1) {
  s.box(x, y, 7, 2, 3);
  const int tip = direction > 0 ? x + 7 : x - 1;
  s.line(tip, y, tip - 3 * direction, y - 3, 3);
  s.line(tip, y + 1, tip - 3 * direction, y + 4, 3);
}
inline void droplet(Sprite &s) {
  s.box(7, 1, 2, 3);
  s.box(6, 4, 4, 2);
  s.box(4, 6, 8, 3);
  s.box(3, 9, 10, 3);
  s.box(4, 12, 8, 2);
  s.box(6, 14, 4, 1, 4);
  s.box(4, 9, 2, 3, 3);
  s.point(6, 7, 3);
  s.box(8, 12, 3, 1, 4);
}
inline void rock(Sprite &s) {
  s.box(5, 3, 6, 1);
  s.box(3, 4, 10, 2);
  s.box(2, 6, 12, 6);
  s.box(4, 12, 8, 2, 4);
  s.box(3, 5, 4, 2, 3);
  s.line(8, 6, 11, 10, 4);
}
}

inline void drawTool(ImDrawList *draw, ImVec2 topLeft, float size, int toolId, ImU32 tint) {
  Detail::Sprite s;
  switch (toolId) {
  case 0:
    s.line(5, 10, 12, 3);
    s.line(6, 11, 13, 4);
    s.line(7, 9, 12, 4, 3);
    s.box(2, 10, 5, 3);
    s.box(1, 13, 4, 2);
    s.point(2, 10, 3);
    break;
  case 3:
    for (int y = 0; y < 7; ++y)
      s.box(7 - y / 2, 3 + y, 6, 1, y < 4 ? 3 : 2);
    s.box(3, 10, 7, 3);
    s.box(3, 13, 10, 1, 4);
    break;
  case 17:
    s.box(4, 6, 8, 6);
    s.box(5, 2, 2, 6);
    s.box(8, 1, 2, 7);
    s.box(11, 4, 2, 7);
    s.box(2, 7, 2, 3);
    s.box(5, 12, 6, 3, 4);
    s.box(6, 3, 1, 5, 3);
    s.box(9, 2, 1, 5, 3);
    break;
  case 9:
    s.box(3, 9, 9, 3);
    s.box(2, 12, 3, 2, 4);
    s.box(10, 10, 3, 4, 4);
    s.line(5, 9, 10, 4, 3);
    s.box(10, 2, 4, 4);
    s.point(11, 2, 3);
    s.point(2, 6, 3);
    s.point(4, 4, 3);
    break;
  case 13:
    s.box(3, 3, 3, 8);
    s.box(10, 3, 3, 8);
    s.box(4, 11, 8, 3);
    s.box(3, 3, 3, 3, 3);
    s.box(10, 3, 3, 3, 3);
    s.box(6, 12, 4, 1, 4);
    s.point(7, 4, 3);
    s.point(8, 2, 3);
    break;
  case 10:
    s.box(1, 6, 6, 5);
    s.box(2, 5, 3, 1, 3);
    Detail::arrow(s, 7, 7);
    break;
  case 11:
    s.box(1, 4, 9, 1);
    s.box(3, 7, 10, 1, 3);
    s.box(1, 10, 8, 1);
    s.box(10, 2, 3, 3);
    s.box(12, 6, 2, 2, 3);
    s.box(9, 11, 3, 2);
    break;
  case 12:
    s.box(2, 7, 5, 6);
    s.box(5, 5, 5, 3, 3);
    s.box(8, 4, 3, 3);
    s.box(11, 2, 2, 2, 3);
    s.point(14, 4, 3);
    s.box(12, 7, 2, 2);
    s.point(14, 10);
    break;
  case 14:
    s.box(5, 5, 6, 7);
    s.box(3, 7, 10, 3);
    s.box(7, 3, 2, 10, 3);
    s.box(6, 6, 4, 4, 3);
    s.line(2, 2, 4, 4);
    s.line(12, 3, 14, 1);
    s.line(2, 13, 4, 11);
    s.line(12, 12, 14, 14);
    break;
  case 15:
  case 16:
    s.box(7, 2, 2, 10);
    s.box(5, 2, 6, 1, 3);
    s.box(4, 7, 8, 2);
    s.line(2, 10, 5, 13);
    s.box(5, 13, 6, 1);
    s.line(10, 13, 13, 10);
    s.box(2, 9, 1, 3);
    s.box(13, 9, 1, 3);
    if (toolId == 16) {
      s.line(2, 14, 14, 2, 1);
      s.line(1, 14, 13, 2, 3);
    }
    break;
  case 1:
    s.box(6, 7, 5, 7);
    s.box(3, 9, 3, 4);
    s.box(8, 3, 2, 7);
    s.box(10, 5, 2, 5);
    s.box(5, 6, 2, 5);
    s.box(6, 11, 4, 3, 3);
    s.box(7, 9, 2, 4, 3);
    break;
  case 2:
    s.box(7, 1, 2, 14, 3);
    s.box(1, 7, 14, 2, 3);
    s.line(3, 3, 12, 12);
    s.line(3, 12, 12, 3);
    s.line(5, 1, 8, 4, 3);
    s.line(10, 1, 7, 4, 3);
    s.line(5, 14, 8, 11, 3);
    s.line(10, 14, 7, 11, 3);
    break;
  case 7:
    s.box(4, 2, 7, 1, 3);
    s.box(2, 4, 2, 6);
    s.box(4, 10, 7, 2);
    s.box(11, 4, 2, 6);
    s.box(4, 3, 7, 1);
    s.box(4, 4, 2, 2, 3);
    s.line(10, 11, 14, 15);
    s.line(11, 11, 15, 15, 3);
    break;
  case 20:
    s.box(8, 1, 4, 2, 3);
    s.box(6, 3, 5, 3);
    s.box(4, 6, 8, 2, 3);
    s.box(8, 8, 3, 2);
    s.box(6, 10, 3, 2);
    s.line(7, 12, 4, 15, 3);
    break;
  case 21:
    s.box(7, 1, 4, 2, 3);
    s.box(5, 3, 4, 3);
    s.box(4, 6, 7, 2, 3);
    s.line(9, 8, 6, 11);
    s.box(2, 12, 12, 1, 3);
    s.box(4, 14, 8, 1);
    break;
  case 22:
    s.box(1, 5, 6, 1, 3);
    s.box(1, 10, 6, 1);
    s.box(0, 6, 2, 4);
    s.box(6, 6, 2, 4);
    s.box(8, 5, 6, 1, 3);
    s.box(8, 10, 6, 1);
    s.box(8, 6, 2, 4);
    s.box(13, 6, 2, 4);
    s.box(5, 7, 6, 2, 3);
    break;
  case 23:
    s.box(0, 5, 5, 1, 3);
    s.box(0, 10, 5, 1);
    s.box(0, 6, 2, 4);
    s.box(11, 5, 5, 1, 3);
    s.box(11, 10, 5, 1);
    s.box(14, 6, 2, 4);
    s.line(6, 2, 9, 5, 3);
    s.line(6, 13, 9, 10, 3);
    break;
  case 24:
    s.line(4, 11, 12, 3, 3);
    s.line(5, 12, 13, 4);
    s.line(6, 11, 13, 4, 4);
    s.box(1, 11, 4, 4);
    s.box(2, 11, 2, 2, 3);
    s.line(5, 8, 8, 11, 3);
    break;
  case 25:
    s.box(2, 4, 9, 5);
    s.box(2, 4, 7, 1, 3);
    s.box(4, 9, 3, 5, 4);
    s.box(11, 5, 2, 3, 3);
    s.line(13, 6, 15, 6);
    s.box(0, 5, 2, 3, 4);
    break;
  case 26:
    s.box(5, 1, 6, 2, 3);
    s.box(4, 3, 8, 1);
    s.box(2, 4, 12, 7);
    s.box(3, 5, 3, 2, 3);
    s.box(2, 10, 12, 2, 4);
    s.line(5, 13, 8, 15, 3);
    s.line(8, 15, 11, 13, 3);
    break;
  case 27:
    s.box(1, 3, 14, 4);
    s.box(2, 3, 12, 1, 3);
    s.box(1, 6, 14, 1, 4);
    s.box(3, 7, 3, 7);
    s.box(10, 7, 3, 7);
    s.box(4, 8, 1, 5, 3);
    s.box(11, 8, 1, 5, 3);
    break;
  case 30:
    s.box(3, 3, 10, 11);
    s.box(5, 1, 6, 3, 3);
    s.box(4, 4, 8, 1, 3);
    s.box(7, 6, 2, 6, 3);
    s.box(5, 8, 6, 2, 3);
    s.box(3, 13, 10, 1, 4);
    break;
  case 29:
    s.box(2, 4, 12, 4, 3);
    s.box(3, 8, 4, 6);
    s.box(3, 12, 4, 2, 4);
    s.box(11, 4, 3, 1, 4);
    break;
  case 28:
    s.box(3, 2, 3, 4, 4);
    s.line(5, 5, 9, 9, 3);
    s.box(7, 7, 6, 2);
    s.box(5, 9, 9, 2, 3);
    s.box(4, 11, 10, 2);
    s.box(6, 13, 6, 1, 4);
    break;
  default:
    s.box(4, 4, 8, 8);
    s.box(5, 5, 3, 2, 3);
    break;
  }
  s.render(draw, topLeft, size, tint);
}

inline void drawObject(ImDrawList *draw, ImVec2 p, float size, int kind, ImU32 tint) {
  Detail::Sprite s;
  switch (kind) {
  case 0:
    s.box(1, 6, 14, 4);
    s.box(2, 6, 12, 1, 3);
    break;
  case 1:
    s.box(2, 3, 12, 10);
    s.line(4, 4, 11, 4, 3);
    s.box(12, 5, 1, 7, 4);
    break;
  case 2:
    s.box(3, 4, 10, 10);
    s.box(5, 2, 8, 2, 3);
    s.box(3, 4, 2, 2, 3);
    s.box(11, 6, 2, 8, 4);
    break;
  case 3:
    Detail::rock(s);
    s.box(6, 2, 4, 2, 3);
    break;
  case 4:
    s.box(3, 2, 10, 12);
    s.box(4, 3, 8, 1, 3);
    s.box(4, 8, 8, 1, 4);
    s.box(10, 6, 2, 2, 3);
    break;
  case 5:
    s.box(1, 6, 14, 4);
    s.box(6, 3, 4, 10);
    s.box(3, 2, 10, 2, 3);
    s.box(7, 0, 2, 3, 3);
    break;
  case 6:
    s.box(2, 2, 12, 12);
    s.box(3, 3, 10, 10, 4);
    s.line(3, 3, 12, 12, 3);
    s.line(12, 3, 3, 12, 3);
    break;
  case 7:
    s.box(3, 2, 3, 9);
    s.box(4, 8, 9, 3);
    s.box(4, 11, 2, 4);
    s.box(11, 11, 2, 4);
    s.box(4, 2, 1, 6, 3);
    break;
  case 8:
    s.box(1, 4, 14, 3);
    s.box(3, 7, 2, 8);
    s.box(11, 7, 2, 8);
    s.box(2, 4, 12, 1, 3);
    break;
  case 9:
    s.box(4, 2, 8, 12);
    s.box(3, 4, 10, 8);
    s.box(3, 5, 10, 2, 4);
    s.box(3, 10, 10, 2, 4);
    s.box(5, 2, 6, 1, 3);
    break;
  case 10:
    s.box(6, 1, 4, 5);
    s.box(4, 6, 8, 8);
    s.box(5, 7, 1, 5, 3);
    s.box(6, 1, 4, 1, 3);
    break;
  case 11:
    s.box(5, 2, 6, 2);
    s.box(6, 4, 4, 2);
    s.box(3, 6, 10, 6);
    s.box(5, 12, 6, 2, 4);
    s.box(4, 7, 2, 3, 3);
    break;
  case 12:
    s.box(1, 2, 14, 12);
    for (int y = 5; y < 14; y += 4)
      s.box(1, y, 14, 1, 4);
    s.box(7, 2, 1, 4, 4);
    s.box(4, 6, 1, 4, 4);
    s.box(11, 6, 1, 4, 4);
    s.box(7, 10, 1, 4, 4);
    break;
  case 13:
    s.box(2, 2, 10, 5, 3);
    s.box(6, 7, 3, 8);
    s.box(6, 13, 3, 2, 4);
    break;
  case 14:
    s.box(3, 3, 12, 4, 3);
    s.line(0, 4, 4, 7);
    s.box(6, 7, 5, 4);
    s.box(3, 11, 10, 3);
    break;
  case 15:
    s.box(2, 2, 5, 10);
    s.box(4, 9, 10, 5);
    s.box(3, 3, 2, 7, 3);
    s.box(13, 10, 2, 4, 4);
    break;
  case 16:
    for (int y = 2; y < 14; ++y)
      s.box(2, 14 - y, y, 1);
    s.line(2, 13, 13, 2, 3);
    break;
  case 17:
    s.box(4, 2, 8, 2);
    s.box(2, 4, 12, 8);
    s.box(4, 12, 8, 2);
    s.box(5, 5, 6, 6, 1);
    s.box(7, 7, 2, 2, 3);
    s.line(4, 4, 11, 11, 3);
    s.line(11, 4, 4, 11, 3);
    break;
  case 18:
    s.box(2, 2, 12, 12);
    s.box(4, 4, 8, 8, 1);
    s.line(5, 9, 9, 5, 3);
    s.line(8, 10, 10, 8, 3);
    break;
  case 19:
    s.box(2, 4, 12, 4, 3);
    s.box(3, 8, 4, 6);
    s.box(3, 12, 4, 2, 4);
    s.box(10, 4, 4, 1, 4);
    break;
  case 20:
    s.box(1, 5, 14, 3, 3);
    s.box(0, 8, 5, 3);
    s.box(6, 8, 3, 5);
    s.box(10, 3, 2, 2);
    s.box(9, 9, 4, 2, 4);
    break;
  case 21:
    s.box(0, 5, 15, 3, 3);
    s.box(0, 8, 5, 3);
    s.box(6, 8, 3, 4);
    s.box(10, 7, 4, 2, 4);
    break;
  default:
    s.box(6, 1, 4, 4, 3);
    s.box(5, 6, 6, 5);
    s.line(4, 7, 2, 10, 3);
    s.line(11, 7, 13, 10, 3);
    s.line(6, 11, 4, 15, 3);
    s.line(9, 11, 11, 15, 3);
    break;
  }
  s.render(draw, p, size, tint);
}

inline void drawMaterial(ImDrawList *draw, ImVec2 topLeft, float size, int materialId,
                         ImU32 baseColor) {
  Detail::Sprite s;
  switch (materialId) {
  case 2:
  case 7:
  case 8:
  case 30:
  case 31:
  case 32:
  case 33:
  case 34:
  case 35:
  case 45:
  case 48:
    Detail::droplet(s);
    if (materialId == 31) {
      s.box(8, 8, 3, 1, 3);
      s.box(9, 7, 1, 3, 3);
    }
    if (materialId == 8 || materialId == 34) {
      s.box(8, 8, 3, 1, 4);
      s.box(9, 7, 1, 3, 4);
    }
    if (materialId == 35 || materialId == 45 || materialId == 48) {
      s.line(8, 5, 6, 9, 3);
      s.line(6, 9, 10, 11, 3);
      s.box(8, 12, 2, 1, 3);
    }
    if (materialId == 7 || materialId == 32) {
      s.box(7, 9, 4, 2, 4);
      s.point(9, 12, 3);
    }
    if (materialId == 33 || materialId == 30) {
      s.box(8, 6, 1, 5, 4);
      s.point(7, 12, 3);
    }
    break;
  case 1:
  case 11:
  case 12:
  case 13:
  case 14:
  case 15:
  case 16:
  case 19:
  case 67:
  case 68:
    s.box(7, 3, 2, 2, 3);
    s.box(4, 6, 3, 3);
    s.box(9, 7, 3, 2, 3);
    s.box(2, 10, 3, 3);
    s.box(6, 11, 3, 3, 4);
    s.box(11, 11, 3, 3);
    if (materialId == 14) {
      s.point(8, 2, 3);
      s.box(5, 9, 1, 1, 3);
    }
    if (materialId == 12 || materialId == 67) {
      s.box(6, 7, 4, 3);
      s.box(7, 7, 2, 1, 3);
    }
    break;
  case 6:
  case 40:
  case 41:
  case 46:
  case 47:
    s.box(3, 6, 10, 5);
    s.box(5, 3, 5, 4);
    s.box(2, 8, 12, 3);
    s.box(4, 11, 8, 2, 4);
    s.box(5, 4, 3, 2, 3);
    s.box(3, 7, 2, 2, 3);
    if (materialId == 40) {
      s.box(4, 1, 1, 2, 3);
      s.box(11, 2, 1, 2);
    }
    if (materialId == 41) {
      s.box(6, 8, 1, 1, 1);
      s.box(9, 8, 1, 1, 1);
      s.box(7, 10, 2, 1, 1);
    }
    if (materialId == 46) {
      s.box(7, 5, 1, 5, 3);
      s.box(10, 5, 1, 5, 3);
      s.box(8, 7, 2, 1, 3);
    }
    if (materialId == 47) {
      s.box(5, 7, 2, 3, 4);
      s.box(9, 7, 2, 3, 3);
    }
    break;
  case 4:
    s.box(3, 2, 10, 12);
    s.box(4, 2, 1, 12, 3);
    s.box(11, 3, 1, 11, 4);
    s.line(7, 3, 8, 7, 4);
    s.line(8, 7, 6, 11, 4);
    s.box(8, 11, 2, 2, 3);
    break;
  case 71:
    s.box(4, 3, 8, 11);
    s.box(5, 2, 6, 2, 3);
    s.box(5, 12, 6, 2, 4);
    s.box(6, 6, 4, 4, 3);
    s.box(7, 7, 2, 2, 4);
    break;
  case 72:
    s.box(2, 9, 12, 4);
    s.box(4, 7, 8, 3);
    s.box(6, 5, 4, 3);
    s.box(3, 9, 4, 1, 3);
    s.point(9, 10, 4);
    s.point(11, 11, 3);
    break;
  case 73:
    s.box(3, 4, 10, 9);
    s.box(4, 4, 8, 1, 3);
    s.box(3, 12, 10, 1, 4);
    s.line(7, 6, 6, 10, 3);
    s.line(6, 10, 9, 10, 3);
    break;
  case 21:
  case 3:
  case 69:
  case 70:
    s.box(2, 3, 12, 10);
    s.box(3, 4, 10, 1, 3);
    s.box(2, 7, 12, 1, 4);
    s.box(7, 3, 1, 4, 4);
    s.box(5, 8, 1, 5, 4);
    s.box(11, 8, 1, 5, 4);
    if (materialId == 70) {
      s.box(3, 10, 10, 1, 3);
      s.box(9, 4, 1, 8, 3);
    }
    if (materialId == 69) {
      s.box(4, 5, 1, 1, 4);
      s.box(9, 9, 1, 2, 3);
    }
    break;
  case 22:
  case 29:
  case 59:
    s.box(5, 2, 6, 1, 3);
    s.box(3, 3, 10, 9);
    s.box(4, 12, 8, 2, 4);
    s.box(4, 4, 1, 6, 3);
    s.line(6, 10, 11, 5, 3);
    s.point(10, 10, 3);
    if (materialId == 29) {
      s.line(7, 4, 10, 7, 4);
      s.line(10, 7, 8, 11, 4);
    }
    if (materialId == 59) {
      s.box(2, 7, 2, 5);
      s.box(12, 5, 2, 7, 3);
    }
    break;
  case 23:
  case 24:
    s.box(5, 3, 7, 2, 3);
    s.box(3, 5, 10, 5);
    s.box(2, 10, 12, 3, 4);
    s.line(4, 5, 11, 5, 3);
    s.box(12, 6, 1, 5, 4);
    if (materialId == 24) {
      s.box(5, 6, 2, 2, 4);
      s.box(9, 9, 2, 2, 3);
    }
    break;
  case 25:
    s.box(5, 2, 6, 2);
    s.box(3, 4, 10, 8);
    s.box(5, 12, 6, 2, 4);
    s.box(6, 5, 4, 6, 0);
    s.box(4, 4, 1, 4, 3);
    s.box(11, 9, 1, 3, 4);
    break;
  case 5:
    drawTool(draw, topLeft, size, 1, baseColor);
    return;
  default:
    Detail::rock(s);
    if (materialId == 56 || materialId == 57) {
      s.box(5, 7, 2, 2, 3);
      s.box(9, 10, 2, 2, 3);
      s.point(10, 5, 3);
    } else if (materialId == 52 || materialId == 53 || materialId == 55) {
      s.box(3, 8, 9, 1, 4);
      s.box(5, 11, 6, 1, 3);
    } else if (materialId == 44) {
      s.line(8, 4, 5, 11, 3);
      s.line(8, 4, 11, 11, 4);
    } else if (materialId == 54) {
      s.point(5, 9, 3);
      s.point(10, 7, 3);
      s.point(7, 11, 1);
      s.point(11, 10, 1);
    }
    break;
  }
  s.render(draw, topLeft, size, baseColor);
}
}
