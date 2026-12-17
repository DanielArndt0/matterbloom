#pragma once

#include "MaterialDB.h"
#include "PixelIcons.h"
#include "Units.h"
#include "SandboxObjects.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

namespace LaboratoryHud {
struct Rect {
  ImVec2 min{}, max{};
  bool contains(float x, float y) const {
    return x >= min.x && y >= min.y && x < max.x && y < max.y;
  }
};

struct HotbarState {
  int tool = 0, radius = 4, shape = 0;
  float force = 20, angle = 35, thermal = .10f, scale = 1;
  float volts = 1200, connectionStrengthKN = 100;
  int weaponKind = 0, weaponAmmo = 0;
  int polarity = 1, connectionType = 0, objectKind = 0, objectWidth = 16, objectHeight = 4;
  bool continuous = false, filled = false, canPaste = false, hasSelection = false;
  const char *materialName = nullptr;
  Units::Temperature temperatureUnit = Units::Temperature::Celsius;
};

struct HotbarResult {
  Rect bounds;
  bool toolChanged = false, copyRequested = false, rotateRequested = false, cancelRequested = false,
       reloadRequested = false;
};

struct PaletteState {
  char search[96]{};
  int category = 0;
  bool favoritesOnly = false, objectTab = false;
  char objectSearch[96]{};
};

inline float scaleOf(float scale) { return std::clamp(scale, 1.f, 1.5f); }
inline constexpr int tools[] = {0, 3,  17, 9,  13, 10, 11, 12, 14, 15, 16, 1,  2,
                                7, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 29, 30};
inline constexpr const char *names[] = {
    "Pintar",  "Apagar",      "Arrastar",      "Lançar objeto", "Atração",
    "Impulso", "Vento",       "Jato",          "Explosão",      "Fixar",
    "Soltar",  "Aquecer",     "Resfriar",      "Inspeção",      "Selecionar",
    "Colar",   "Eletrificar", "Descarregar",   "Conectar",      "Remover ligação",
    "Cortar",  "Perfurar",    "Aplicar carga", "Objetos",       "Armas",
    "Curar"};
inline constexpr const char *hints[] = {
    "Desenhe matéria. Escolha pincel, linha, retângulo ou círculo.",
    "Apague matéria. Escolha pincel, linha, retângulo ou círculo.",
    "Segure um corpo solto pelo ponto escolhido. Roda ajusta a força. Segure G para usar a mão a "
    "partir de outra ferramenta.",
    "Lance um objeto coeso. Direito mira; esquerdo dispara. Roda ajusta a força.",
    "Atraia matéria para o cursor. Roda ajusta a força.",
    "Aplique um impacto direcional. Roda ajusta a força.",
    "Sopre ar na direção escolhida. Roda ajusta a força.",
    "Emita um jato de matéria. Direito mira; esquerdo dispara.",
    "Aplique um impulso radial. Roda ajusta a força.",
    "Fixe a estrutura ao laboratório.",
    "Solte uma estrutura fixada para voltar a cair.",
    "Transfira calor à região do pincel. Roda ajusta a intensidade térmica.",
    "Retire calor da região do pincel. Roda ajusta a intensidade térmica.",
    "Aponte para consultar material, temperatura, pressão e velocidade.",
    "Arraste uma região durante a montagem e copie a seleção.",
    "Posicione a cópia com a prévia; gire em passos de 90 graus antes de colocar.",
    "Aplique potencial elétrico. Condutores redistribuem a carga; isolantes resistem à condução.",
    "Retire a carga elétrica da região escolhida.",
    "Clique em dois pontos para conectar corpos. A resistência limita a força suportada.",
    "Remova ligações próximas ao cursor sem apagar a matéria.",
    "Arraste para cortar a estrutura, com prévia da espessura.",
    "Perfure uma abertura circular na matéria.",
    "Aplique força à estrutura para testar sua sustentação. Roda ajusta a força.",
    "Monte vigas, placas, blocos, pesos, comportas e válvulas com o material selecionado.",
    "Direito posiciona e empunha a arma física. Aponte com o mouse e segure esquerdo para atirar. "
    "A munição é finita.",
    "Feche feridas e recupere a capacidade dos tecidos presentes. Partes perdidas não são "
    "recriadas. G: mão temporária."};

inline constexpr int toolCount = static_cast<int>(sizeof(tools) / sizeof(tools[0]));

inline int toolIndex(int tool) {
  for (int i = 0; i < toolCount; ++i)
    if (tools[i] == tool)
      return i;
  return 0;
}

inline Rect hotbarBounds(ImVec2 display, const HotbarState &state) {
  const float scale = scaleOf(state.scale), padding = 8 * scale, gap = 4 * scale,
              button = 40 * scale;
  const float available = std::max(button + padding * 2, display.x - 20);
  const int columns =
      std::clamp(static_cast<int>((available - padding * 2 + gap) / (button + gap)), 1, toolCount);
  const int rows = (toolCount + columns - 1) / columns;
  const float width = columns * button + (columns - 1) * gap + padding * 2;
  const float height = padding * 2 + rows * button + (rows - 1) * gap + 58 * scale;
  const ImVec2 pos(std::floor((display.x - width) * .5f),
                   std::max(8.f, std::floor(display.y - height - 10)));
  return {pos, {pos.x + width, pos.y + height}};
}

inline void panelFrame(ImDrawList *draw, Rect rect) {
  const ImVec2 p = rect.min, e = rect.max;
  draw->AddRectFilled({p.x + 3, p.y}, {e.x - 3, e.y}, IM_COL32(16, 18, 35, 255));
  draw->AddRectFilled({p.x, p.y + 3}, {e.x, e.y - 3}, IM_COL32(16, 18, 35, 255));
  draw->AddRectFilled({p.x + 2, p.y + 2}, {e.x - 2, e.y - 2}, IM_COL32(83, 86, 122, 255));
  draw->AddRectFilled({p.x + 5, p.y + 5}, {e.x - 5, e.y - 5}, IM_COL32(32, 35, 55, 255));
  draw->AddRectFilled({p.x + 8, p.y + 4}, {std::min(e.x - 8, p.x + 46), p.y + 6},
                      IM_COL32(125, 225, 193, 255));
}

inline ImU32 opacity(ImU32 color) {
  const auto alpha =
      static_cast<ImU32>(((color >> IM_COL32_A_SHIFT) & 255) * ImGui::GetStyle().Alpha);
  return (color & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
}

inline bool button(const char *id, ImVec2 size, bool selected = false) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton(id, size);
  const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const ImVec2 e(p.x + size.x, p.y + size.y);
  const ImU32 border = selected  ? IM_COL32(133, 238, 193, 255)
                       : hovered ? IM_COL32(166, 193, 255, 255)
                                 : IM_COL32(91, 108, 147, 255);
  const ImU32 fill = active     ? IM_COL32(46, 71, 87, 255)
                     : selected ? IM_COL32(40, 91, 77, 255)
                     : hovered  ? IM_COL32(50, 64, 92, 255)
                                : IM_COL32(29, 44, 61, 255);
  draw->AddRectFilled({p.x, p.y + 2}, e, opacity(IM_COL32(10, 18, 31, 255)));
  draw->AddRectFilled(p, {e.x, e.y - 2}, opacity(border));
  draw->AddRectFilled({p.x + 2, p.y + 2}, {e.x - 2, e.y - 4}, opacity(fill));
  if (selected)
    draw->AddRectFilled({p.x + 3, e.y - 5}, {e.x - 3, e.y - 3},
                        opacity(IM_COL32(125, 236, 178, 255)));
  return clicked;
}

inline void constructionIcon(ImDrawList *draw, ImVec2 p, float size, int tool) {
  const float unit = std::max(1.f, std::floor(size / 16));
  p.x = std::floor(p.x);
  p.y = std::floor(p.y);
  const ImU32 pale = opacity(IM_COL32(255, 222, 146, 255)),
              shade = opacity(IM_COL32(117, 174, 197, 255));
  auto box = [&](int x, int y, int w, int h, ImU32 color) {
    draw->AddRectFilled({p.x + x * unit, p.y + y * unit},
                        {p.x + (x + w) * unit, p.y + (y + h) * unit}, color);
  };
  if (tool == 18) {
    for (int i = 2; i < 14; i += 3) {
      box(i, 2, 2, 1, pale);
      box(i, 13, 2, 1, pale);
      box(2, i, 1, 2, pale);
      box(13, i, 1, 2, pale);
    }
    box(6, 6, 4, 4, shade);
  } else {
    box(3, 3, 9, 11, shade);
    box(5, 1, 8, 11, pale);
    box(7, 3, 4, 1, shade);
    box(7, 5, 4, 1, shade);
    box(7, 7, 3, 1, shade);
  }
}

inline void tip(const char *text) {
  if (ImGui::IsItemHovered()) {
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(340);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
}

inline HotbarResult drawHotbar(ImVec2 display, HotbarState &state) {
  HotbarResult result;
  result.bounds = hotbarBounds(display, state);
  const float scale = scaleOf(state.scale), gap = 4 * scale, cell = 40 * scale;
  const ImVec2 size(result.bounds.max.x - result.bounds.min.x,
                    result.bounds.max.y - result.bounds.min.y);
  const int columns =
      std::clamp(static_cast<int>((size.x - 16 * scale + gap) / (cell + gap) + .01f), 1, toolCount);
  ImGui::SetNextWindowPos(result.bounds.min, ImGuiCond_Always);
  ImGui::SetNextWindowSize(size, ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8 * scale, 8 * scale});
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4 * scale, 3 * scale});
  ImGui::Begin("Ferramentas##compact-hud", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::SetWindowFontScale(scale);
  panelFrame(ImGui::GetWindowDrawList(), result.bounds);
  for (int i = 0; i < toolCount; ++i) {
    if (i % columns)
      ImGui::SameLine();
    ImGui::PushID(tools[i]);
    const bool disabled = tools[i] == 19 && !state.canPaste;
    if (disabled)
      ImGui::BeginDisabled();
    if (button("##tool", {cell, cell}, state.tool == tools[i])) {
      state.tool = tools[i];
      result.toolChanged = true;
    }
    const ImVec2 p = ImGui::GetItemRectMin();
    const float icon = 16 * std::max(1.f, std::floor(32 * scale / 16));
    const ImVec2 origin(std::floor(p.x + (cell - icon) * .5f),
                        std::floor(p.y + (cell - icon) * .5f - 1));
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImU32 tint = tools[i] == 1 || tools[i] == 14 ? IM_COL32(255, 162, 100, 255)
                       : tools[i] == 2 || tools[i] == 11 || tools[i] == 12
                           ? IM_COL32(129, 213, 255, 255)
                       : tools[i] == 13 ? IM_COL32(219, 164, 255, 255)
                                        : IM_COL32(255, 221, 140, 255);
    if (tools[i] == 18 || tools[i] == 19)
      constructionIcon(draw, origin, icon, tools[i]);
    else
      PixelIcons::drawTool(draw, origin, icon, tools[i], opacity(tint));
    if (disabled)
      ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::BeginTooltip();
      ImGui::PushTextWrapPos(340 * scale);
      ImGui::TextUnformatted(names[i]);
      ImGui::TextUnformatted(disabled ? "Copie uma seleção primeiro." : hints[i]);
      ImGui::PopTextWrapPos();
      ImGui::EndTooltip();
    }
    ImGui::PopID();
  }
  const int index = toolIndex(state.tool);
  ImGui::TextColored({1, .83f, .5f, 1}, "%s", names[index]);
  if (state.materialName && (state.tool == 0 || state.tool == 9 || state.tool == 12)) {
    ImGui::SameLine();
    ImGui::TextDisabled("| %s", state.materialName);
  }
  if (state.tool == 27) {
    ImGui::SameLine();
    ImGui::TextDisabled(
        "| %s",
        SandboxObjects::definition(static_cast<SandboxObjects::Kind>(state.objectKind)).label);
  }
  const bool force = (state.tool >= 9 && state.tool <= 14) || state.tool == 17 || state.tool == 26;
  const bool thermal = state.tool == 1 || state.tool == 2;
  const bool drawing = state.tool == 0 || state.tool == 3;
  const bool radius = state.tool != 7 && state.tool != 17 && state.tool != 18 && state.tool != 19 &&
                      state.tool != 22 && state.tool != 27 && state.tool != 29 &&
                      !(drawing && state.shape >= 2 && state.filled);
  if (force) {
    ImGui::SetNextItemWidth(130 * scale);
    ImGui::SliderFloat("Força", &state.force, 1, 100, state.tool == 26 ? "%.0f kN" : "%.0f%%");
    tip(state.tool == 26 ? "Carga de 1 a 100 kN; padrão 20 kN. Segure para aplicar a força a cada "
                           "passo físico. Roda ajusta."
                         : "Potência de 1 a 100%; padrão 20%. Roda ajusta a força. No arraste cada "
                           "ponto permite até 1500 N.");
    if (radius)
      ImGui::SameLine();
  }
  if (radius) {
    ImGui::SetNextItemWidth(84 * scale);
    ImGui::SliderInt(drawing && state.shape > 0 ? "Espessura" : "Raio", &state.radius, 1, 35,
                     "%d cel");
    tip("Tamanho de 1 a 35 células; padrão 4. Roda ajusta durante a pintura; Shift + roda nas "
        "outras ferramentas.");
  }
  if (state.tool == 0 || state.tool == 3) {
    if (radius)
      ImGui::SameLine();
    ImGui::SetNextItemWidth(126 * scale);
    const char *shapes[] = {"Pincel", "Linha", "Retângulo", "Círculo"};
    ImGui::Combo("Forma", &state.shape, shapes, 4);
    if (state.shape >= 2) {
      ImGui::SameLine();
      ImGui::Checkbox("Preenchido", &state.filled);
    }
  } else if (thermal) {
    ImGui::SameLine();
    float delta = Units::thermalDelta(state.thermal, state.temperatureUnit);
    ImGui::SetNextItemWidth(170 * scale);
    const char *unit = Units::temperatureName(state.temperatureUnit);
    const std::string format = std::string("%.1f ") + unit;
    if (ImGui::SliderFloat(state.tool == 1 ? "Aquecer" : "Resfriar", &delta,
                           Units::thermalDelta(.02f, state.temperatureUnit),
                           Units::thermalDelta(1.f, state.temperatureUnit), format.c_str()))
      state.thermal = Units::fromThermalDelta(delta, state.temperatureUnit);
    tip("Intensidade térmica calibrada da ferramenta; roda ajusta. O efeito real depende da "
        "temperatura e das propriedades do material.");
  } else if (state.tool >= 9 && state.tool <= 12) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80 * scale);
    ImGui::SliderFloat("Ângulo", &state.angle, -180, 180, "%.0f°");
    ImGui::SameLine();
    ImGui::Checkbox("Contínuo", &state.continuous);
  } else if (state.tool == 13 || state.tool == 14) {
    ImGui::SameLine();
    ImGui::Checkbox("Contínuo", &state.continuous);
  } else if (state.tool == 18) {
    if (!state.hasSelection)
      ImGui::BeginDisabled();
    result.copyRequested = ImGui::Button("Copiar seleção", {150 * scale, 26 * scale});
    if (!state.hasSelection)
      ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Arraste para selecionar");
  } else if (state.tool == 19) {
    result.rotateRequested = ImGui::Button("Girar 90°", {115 * scale, 26 * scale});
    ImGui::SameLine();
    result.cancelRequested = ImGui::Button("Cancelar", {100 * scale, 26 * scale});
    ImGui::SameLine();
    ImGui::TextDisabled("Clique para colocar");
  } else if (state.tool == 20) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130 * scale);
    ImGui::SliderFloat("Potencial", &state.volts, 0, 5000, "%.0f V");
    tip("Potencial aplicado: 0 a 5000 V; padrão 1200 V. A carga e a energia dependem do material.");
    ImGui::SameLine();
    if (ImGui::Button(state.polarity < 0 ? "Negativo (-)" : "Positivo (+)"))
      state.polarity = state.polarity < 0 ? 1 : -1;
    tip("Inverte a polaridade da carga aplicada.");
  } else if (state.tool == 21) {
    ImGui::SameLine();
    ImGui::TextDisabled("Clique para retirar carga");
  } else if (state.tool == 22) {
    const char *types[] = {"Dobradiça", "Mola", "Corda", "Rígida"};
    ImGui::SetNextItemWidth(125 * scale);
    ImGui::Combo("Ligação", &state.connectionType, types, 4);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130 * scale);
    ImGui::SliderFloat("Resistência", &state.connectionStrengthKN, 1, 1000, "%.0f kN");
    tip("Força máxima da ligação: 1 a 1000 kN; padrão 100 kN. Sobrecarga rompe a ligação.");
    ImGui::SameLine();
    ImGui::TextDisabled("Escolha dois pontos");
  } else if (state.tool == 23) {
    ImGui::SameLine();
    ImGui::TextDisabled("Clique sobre uma ligação");
  } else if (state.tool == 24 || state.tool == 25) {
    ImGui::SameLine();
    ImGui::TextDisabled(state.tool == 24 ? "Arraste para cortar" : "Clique para perfurar");
  } else if (state.tool == 26) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80 * scale);
    ImGui::SliderFloat("Ângulo", &state.angle, -180, 180, "%.0f°");
    ImGui::SameLine();
    ImGui::TextDisabled("Segure para aplicar");
  } else if (state.tool == 27) {
    ImGui::TextDisabled("Tamanho nativo | R: girar | clique: colocar");
  } else if (state.tool == 29) {
    const char *weapons[] = {"Pistola", "Rifle", "Escopeta"};
    ImGui::SetNextItemWidth(135 * scale);
    ImGui::Combo("Arma", &state.weaponKind, weapons, 3);
    tip("Pistola, rifle ou escopeta; padrão pistola. Roda troca a arma e solta a anterior. Munição "
        "e cadência pertencem ao tempo físico.");
    ImGui::SameLine();
    ImGui::Text("%d tiros", state.weaponAmmo);
    ImGui::SameLine();
    result.reloadRequested = ImGui::SmallButton("Recarregar");
    tip("O jogador fornece um novo lote de cartuchos. A carga de cada lote é limitada; não há "
        "recarga automática.");
    ImGui::SameLine();
    ImGui::TextDisabled("Dir: empunhar | Esq: atirar");
  } else if (state.tool == 30) {
    ImGui::SameLine();
    ImGui::TextDisabled("Clique: curar tecido presente");
    tip("Ação externa do jogador. Fecha feridas e recupera a energia muscular; não recria partes "
        "nem muda sua posição.");
  } else if (state.tool == 7) {
    ImGui::TextDisabled("Aponte para inspecionar a matéria");
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
  return result;
}

inline std::string searchKey(const char *label) {
  std::string result;
  for (std::size_t i = 0; label[i]; ++i) {
    const unsigned char c = static_cast<unsigned char>(label[i]);
    if (c == 0xc3 && label[i + 1]) {
      const unsigned char second = static_cast<unsigned char>(label[++i]);
      if ((second >= 0x80 && second <= 0x85) || (second >= 0xa0 && second <= 0xa5))
        result += 'a';
      else if ((second >= 0x88 && second <= 0x8b) || (second >= 0xa8 && second <= 0xab))
        result += 'e';
      else if ((second >= 0x8c && second <= 0x8f) || (second >= 0xac && second <= 0xaf))
        result += 'i';
      else if ((second >= 0x92 && second <= 0x96) || (second >= 0xb2 && second <= 0xb6))
        result += 'o';
      else if ((second >= 0x99 && second <= 0x9c) || (second >= 0xb9 && second <= 0xbc))
        result += 'u';
      else if (second == 0x87 || second == 0xa7)
        result += 'c';
      continue;
    }
    result += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c);
  }
  return result;
}

inline void clippedLabel(const char *label, Rect bounds) {
  ImDrawList *draw = ImGui::GetWindowDrawList();
  std::string text = label;
  const float available = bounds.max.x - bounds.min.x;
  if (ImGui::CalcTextSize(text.c_str()).x > available) {
    while (!text.empty() && ImGui::CalcTextSize((text + "..").c_str()).x > available) {
      std::size_t end = text.size() - 1;
      while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
        --end;
      text.resize(end);
    }
    text += "..";
  }
  draw->PushClipRect(bounds.min, bounds.max, true);
  draw->AddText(
      {std::floor((bounds.min.x + bounds.max.x - ImGui::CalcTextSize(text.c_str()).x) * .5f),
       bounds.min.y},
      IM_COL32(239, 240, 255, 255), text.c_str());
  draw->PopClipRect();
}

template <class Entry, class Favorite, class Toggle>
bool drawMaterialPalette(const Entry *first, const Entry *last, const MaterialDB &db,
                         PaletteState &state, int &brush, Favorite isFavorite,
                         Toggle toggleFavorite, float requestedScale = 1, bool heading = true) {
  const float scale = scaleOf(requestedScale);
  ImGui::SetWindowFontScale(scale);
  bool selected = false, changed = false;
  if (heading)
    ImGui::TextColored({1, .83f, .5f, 1}, "MATERIAIS");
  const auto &chosen = db.getMaterial(brush);
  const auto color = chosen.baseColor;
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::Dummy({32 * scale, 32 * scale});
  PixelIcons::drawMaterial(ImGui::GetWindowDrawList(), p, 32 * scale, brush,
                           IM_COL32(color.r, color.g, color.b, 255));
  ImGui::SameLine();
  ImGui::BeginGroup();
  const char *label = "Vazio";
  for (auto entry = first; entry != last; ++entry)
    if (db.getId(entry->key) == brush) {
      label = entry->label;
      break;
    }
  ImGui::TextWrapped("%s", label);
  if (ImGui::SmallButton(isFavorite(brush) ? "Favorito *" : "Favoritar +"))
    toggleFavorite(brush);
  ImGui::EndGroup();
  if (ImGui::Button("Todos", {80 * scale, 0})) {
    changed = state.favoritesOnly;
    state.favoritesOnly = false;
  }
  if (state.favoritesOnly)
    tip("Mostrar todos os materiais.");
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Button, state.favoritesOnly
                                             ? ImVec4(.18f, .42f, .33f, 1)
                                             : ImGui::GetStyleColorVec4(ImGuiCol_Button));
  if (ImGui::Button("Favoritos", {-1, 0})) {
    changed = !state.favoritesOnly;
    state.favoritesOnly = true;
  }
  ImGui::PopStyleColor();
  ImGui::SetNextItemWidth(-1);
  changed |= ImGui::InputTextWithHint("##material-search", "Buscar material...", state.search,
                                      sizeof(state.search));
  const char *categories[] = {"Todos", "Minerais", "Fluidos", "Blocos"};
  ImGui::SetNextItemWidth(-1);
  changed |= ImGui::Combo("##material-category", &state.category, categories, 4);
  ImGui::BeginChild("##material-cards", {0, 0}, false);
  if (changed)
    ImGui::SetScrollY(0);
  const float gap = 4 * scale;
  const float available = ImGui::GetContentRegionAvail().x;
  const int columns = std::max(1, static_cast<int>((available + gap) / (62 * scale + gap)));
  const float width = std::floor((available - (columns - 1) * gap) / columns);
  const float height = 64 * scale;
  const std::string filter = searchKey(state.search);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
  int visible = 0;
  for (auto entry = first; entry != last; ++entry) {
    const int id = db.getId(entry->key);
    if (id <= 0 || (state.category && entry->category != state.category - 1) ||
        (state.favoritesOnly && !isFavorite(id)))
      continue;
    if (!filter.empty() && searchKey(entry->label).find(filter) == std::string::npos &&
        searchKey(entry->key).find(filter) == std::string::npos)
      continue;
    if (visible++ % columns)
      ImGui::SameLine();
    ImGui::PushID(id);
    if (button("##material", {width, height}, brush == id)) {
      brush = id;
      selected = true;
    }
    const bool hovered = ImGui::IsItemHovered();
    const Rect rect{ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
    const auto &definition = db.getMaterial(id);
    const auto base = definition.baseColor;
    const float icon = 16 * std::max(1.f, std::floor(32 * scale / 16));
    PixelIcons::drawMaterial(
        ImGui::GetWindowDrawList(),
        {std::floor((rect.min.x + rect.max.x - icon) * .5f), rect.min.y + 4 * scale}, icon, id,
        IM_COL32(base.r, base.g, base.b, 255));
    clippedLabel(entry->label,
                 {{rect.min.x + 3, rect.min.y + 39 * scale}, {rect.max.x - 3, rect.max.y - 4}});
    if (isFavorite(id))
      ImGui::GetWindowDrawList()->AddRectFilled({rect.max.x - 8, rect.min.y + 4},
                                                {rect.max.x - 4, rect.min.y + 8},
                                                IM_COL32(255, 215, 116, 255));
    if (hovered) {
      ImGui::BeginTooltip();
      ImGui::PushTextWrapPos(290 * scale);
      ImGui::TextUnformatted(entry->label);
      if (!definition.description.empty())
        ImGui::TextUnformatted(definition.description.c_str());
      ImGui::PopTextWrapPos();
      ImGui::EndTooltip();
    }
    ImGui::PopID();
  }
  if (!visible)
    ImGui::TextWrapped(state.favoritesOnly
                           ? "Marque materiais como favoritos para montar sua paleta."
                           : "Nenhum material encontrado.");
  ImGui::PopStyleVar();
  ImGui::EndChild();
  return selected;
}
inline bool drawObjectPalette(PaletteState &palette, HotbarState &settings,
                              float requestedScale = 1) {
  const float scale = scaleOf(requestedScale);
  ImGui::SetWindowFontScale(scale);
  bool selected = false;
  ImGui::TextWrapped("Objetos físicos e quebráveis");
  ImGui::SetNextItemWidth(-1);
  ImGui::InputTextWithHint("##object-search", "Buscar objeto...", palette.objectSearch,
                           sizeof(palette.objectSearch));
  ImGui::BeginChild("##object-cards", {0, 0}, false);
  const float gap = 4 * scale, available = ImGui::GetContentRegionAvail().x;
  const int columns = std::max(1, static_cast<int>((available + gap) / (62 * scale + gap)));
  const float width = std::floor((available - (columns - 1) * gap) / columns), height = 80 * scale;
  const std::string filter = searchKey(palette.objectSearch);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
  int visible = 0;
  for (int index = 0; index < SandboxObjects::count(); ++index) {
    const auto &item = SandboxObjects::definition(static_cast<SandboxObjects::Kind>(index));
    if (!filter.empty() && searchKey(item.label).find(filter) == std::string::npos)
      continue;
    if (visible++ % columns)
      ImGui::SameLine();
    ImGui::PushID(index);
    if (button("##object", {width, height}, settings.objectKind == index)) {
      settings.objectKind = index;
      settings.objectWidth = item.width;
      settings.objectHeight = item.height;
      selected = true;
      settings.tool = item.weapon ? 29 : 27;
      if (item.weapon)
        settings.weaponKind = index - static_cast<int>(SandboxObjects::Kind::Pistol);
    }
    const bool hovered = ImGui::IsItemHovered();
    const Rect rect{ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
    const float icon = 16 * std::max(1.f, std::floor(32 * scale / 16));
    if (SandboxObjects::hasPixelPrefab(item.kind)) {
      static const auto sprites = [] {
        std::vector<Construction::Stamp> result;
        for (int i = 0; i < SandboxObjects::count(); ++i) {
          const auto kind = static_cast<SandboxObjects::Kind>(i);
          result.push_back(SandboxObjects::hasPixelPrefab(kind) ? SandboxObjects::makeStamp(kind)
                                                                : Construction::Stamp{});
        }
        return result;
      }();
      const auto &sprite = sprites[index];
      const float pixel = std::max(1.f, std::floor(std::min((width - 6 * scale) / sprite.width,
                                                            48 * scale / sprite.height)));
      const float left = std::floor((rect.min.x + rect.max.x - sprite.width * pixel) * .5f);
      for (const auto &cell : sprite.cells) {
        const auto c = cell.particle.color;
        const ImVec2 a(left + cell.x * pixel, rect.min.y + 4 * scale + cell.y * pixel);
        ImGui::GetWindowDrawList()->AddRectFilled(a, {a.x + pixel, a.y + pixel},
                                                  opacity(IM_COL32(c.r, c.g, c.b, 255)));
      }
    } else
      PixelIcons::drawObject(
          ImGui::GetWindowDrawList(),
          {std::floor((rect.min.x + rect.max.x - icon) * .5f), rect.min.y + 4 * scale}, icon, index,
          opacity(IM_COL32(210, 223, 206, 255)));
    clippedLabel(item.label,
                 {{rect.min.x + 3, rect.min.y + 59 * scale}, {rect.max.x - 3, rect.max.y - 4}});
    if (hovered) {
      ImGui::BeginTooltip();
      ImGui::TextUnformatted(item.label);
      ImGui::TextUnformatted(SandboxObjects::composition(item.kind));
      ImGui::Text("%d × %d células (tamanho nativo)", item.width, item.height);
      ImGui::TextUnformatted(item.weapon
                                 ? "Direito posiciona; esquerdo dispara. Arma física destrutível."
                                 : "Clique no cenário para colocar. R gira antes de posicionar.");
      ImGui::EndTooltip();
    }
    ImGui::PopID();
  }
  if (!visible)
    ImGui::TextWrapped("Nenhum objeto encontrado.");
  ImGui::PopStyleVar();
  ImGui::EndChild();
  return selected;
}

}
