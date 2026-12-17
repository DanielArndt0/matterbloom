#pragma once
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace HumanOverlay {
struct Region {
  bool present = false, connected = false;
  float health = 0, strength = 0, cold = 0, shock = 0;
};
struct Model {
  std::uint32_t id = 0;
  float blood = 1, pain = 0, oxygen = 1, shock = 0, cold = 0, strength = 1;
  double energyJ = 0;
  std::uint32_t flags = 0;
  bool alive = true, conscious = true, supported = false;
  std::array<Region, 13> regions{};
};
inline const char *partName(std::size_t index) {
  constexpr const char *names[] = {"Cabeça",
                                   "Tronco",
                                   "Bacia",
                                   "Braço esquerdo",
                                   "Antebraço esquerdo",
                                   "Braço direito",
                                   "Antebraço direito",
                                   "Coxa esquerda",
                                   "Perna esquerda",
                                   "Coxa direita",
                                   "Perna direita",
                                   "Pé esquerdo",
                                   "Pé direito"};
  return names[std::min(index, std::size_t(12))];
}
inline void content(const Model &model, float scale = 1) {
  ImGui::TextColored({.63f, .95f, .78f, 1}, "BONECO %u", unsigned(model.id));
  ImGui::TextDisabled("%s", !model.alive         ? "Capacidade esgotada"
                            : !model.conscious   ? "Sem controle motor"
                            : model.shock > .35f ? "Resposta ao choque"
                            : model.supported    ? "Apoiado"
                                                 : "Sem apoio");
  ImGui::Separator();
  const auto origin = ImGui::GetCursorScreenPos();
  const float pixel = 3 * scale;
  auto *draw = ImGui::GetWindowDrawList();
  constexpr std::array<std::array<int, 4>, 13> shapes{{{{7, 0, 5, 5}},
                                                       {{6, 6, 7, 9}},
                                                       {{6, 16, 7, 4}},
                                                       {{2, 7, 3, 6}},
                                                       {{1, 14, 3, 6}},
                                                       {{15, 7, 3, 6}},
                                                       {{16, 14, 3, 6}},
                                                       {{6, 21, 3, 7}},
                                                       {{5, 29, 3, 7}},
                                                       {{10, 21, 3, 7}},
                                                       {{11, 29, 3, 7}},
                                                       {{3, 37, 5, 2}},
                                                       {{11, 37, 5, 2}}}};
  int missing = 0;
  for (std::size_t index = 0; index < shapes.size(); ++index) {
    const auto &shape = shapes[index];
    const auto &part = model.regions[index];
    const ImVec2 a(origin.x + (shape[0] + 1) * pixel, origin.y + shape[1] * pixel),
        b(a.x + shape[2] * pixel, a.y + shape[3] * pixel);
    if (!part.present) {
      ++missing;
      draw->AddRect(a, b, IM_COL32(98, 105, 128, 180));
      draw->AddLine(a, b, IM_COL32(144, 112, 118, 180), std::max(1.f, scale));
    } else {
      const float health = std::clamp(part.health, 0.f, 1.f);
      const ImU32 color = !part.connected    ? IM_COL32(174, 121, 181, 255)
                          : part.cold > .35f ? IM_COL32(127, 195, 240, 255)
                          : part.shock > .35f
                              ? IM_COL32(241, 220, 136, 255)
                              : IM_COL32(int(206 - 93 * health), int(89 + 136 * health),
                                         int(105 + 81 * health), 255);
      draw->AddRectFilled(a, b, color);
      draw->AddRect({a.x + scale, a.y + scale}, {b.x - scale, b.y - scale},
                    IM_COL32(35, 49, 61, 160));
    }
    if (ImGui::IsMouseHoveringRect(a, b)) {
      ImGui::BeginTooltip();
      ImGui::TextUnformatted(partName(index));
      if (part.present) {
        ImGui::Text("Integridade %.0f%%", std::clamp(part.health, 0.f, 1.f) * 100);
        ImGui::Text("Força disponível %.0f%%", std::clamp(part.strength, 0.f, 1.f) * 100);
      } else
        ImGui::TextUnformatted("Parte ausente");
      if (part.present && !part.connected)
        ImGui::TextUnformatted("Separada do tronco");
      ImGui::EndTooltip();
    }
  }
  const float x = origin.x + 76 * scale, width = 173 * scale, line = 23 * scale;
  auto bar = [&](int row, const char *label, float value, ImU32 color) {
    value = std::clamp(value, 0.f, 1.f);
    const float y = origin.y + row * line;
    char caption[64];
    std::snprintf(caption, sizeof(caption), "%s %.0f%%", label, value * 100);
    draw->AddText({x, y}, IM_COL32(232, 237, 246, 255), caption);
    draw->AddRectFilled({x, y + 15 * scale}, {x + width, y + 20 * scale},
                        IM_COL32(12, 20, 31, 255));
    if (value > 0)
      draw->AddRectFilled({x + scale, y + 16 * scale},
                          {x + std::floor((width - 2 * scale) * value) + scale, y + 19 * scale},
                          color);
  };
  bar(0, "Sangue", model.blood, IM_COL32(217, 90, 106, 255));
  bar(1, "Dor", model.pain, IM_COL32(238, 170, 103, 255));
  bar(2, "Oxigênio", model.oxygen, IM_COL32(105, 211, 205, 255));
  bar(3, "Choque", model.shock, IM_COL32(237, 221, 144, 255));
  bar(4, "Frio", model.cold, IM_COL32(125, 181, 244, 255));
  ImGui::Dummy({251 * scale, 120 * scale});
  ImGui::Text("Força %.0f%% | Reserva %.1f kJ", std::clamp(model.strength, 0.f, 1.f) * 100,
              model.energyJ / 1000.);
  if (missing)
    ImGui::TextColored({1, .66f, .55f, 1}, "%d parte(s) ausente(s)", missing);
  else
    ImGui::TextDisabled("Integridade regional");
  if (model.flags & 1)
    ImGui::TextColored({1, .47f, .52f, 1}, "Sangramento ativo");
  ImGui::TextDisabled("G: mão | Curar: tratar feridas");
}
}
