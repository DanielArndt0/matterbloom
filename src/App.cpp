#include "CanonicalStepValidation.h"
#include "PrefabImpactValidation.h"
#include "SandboxValidation.h"
#include "Anatomy.h"
#include "HumanOverlay.h"
#include "ProjectileSystem.h"
#include "MaterialDB.h"
#include "World.h"
#include "AqueousMixture.h"
#include "GpuPressureSolver.h"
#include "GpuPhysicsValidation.h"
#include "Units.h"
#include "SimulationTuning.h"
#include "imgui-SFML.h"
#include "imgui.h"
#include "PixelIcons.h"
#include "LaboratoryHud.h"
#include "ConstructionTools.h"
#include "SandboxObjects.h"
#include "SandboxEffects.h"
#include "PhysicalAudio.h"
#include "LiquidMixture.h"
#include <SFML/Audio.hpp>
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif

namespace {
constexpr int INITIAL_WIDTH = 1280;
constexpr int INITIAL_HEIGHT = 800;
constexpr int INITIAL_WORLD_SIZE = 256;
constexpr std::size_t HISTORY_LIMIT = 8;
constexpr int FIRST_FORCE_TOOL = 9;
constexpr int LAST_FORCE_TOOL = 16;
bool fillCanvas = true;

enum class GameScreen { MainMenu, Playing, PauseMenu };

struct MaterialEntry {
  const char *key;
  const char *label;
  int category;
};

constexpr MaterialEntry MATERIALS[] = {{"Sand", "Areia", 0},
                                       {"Stone", "Pedra", 0},
                                       {"Gravel", "Cascalho", 0},
                                       {"Salt", "Sal", 0},
                                       {"Clay", "Argila", 0},
                                       {"Mud", "Lama", 0},
                                       {"Sandstone", "Arenito", 0},
                                       {"Limestone", "Calcario", 0},
                                       {"Granite", "Granito", 0},
                                       {"Shale", "Folhelho", 0},
                                       {"IronOre", "Minerio de ferro", 0},
                                       {"CopperOre", "Minerio de cobre", 0},
                                       {"Coal", "Carvao mineral", 0},
                                       {"Quartz", "Quartzo", 0},
                                       {"FracturedRock", "Rocha fraturada", 0},
                                       {"Wood", "Madeira", 2},
                                       {"Ash", "Cinzas", 0},
                                       {"Water", "Água", 1},
                                       {"Saltwater", "Água salgada", 1},
                                       {"Oil", "Óleo", 1},
                                       {"Fuel", "Combustível", 1},
                                       {"Resin", "Resina", 1},
                                       {"Acid", "Ácido", 1},
                                       {"Alkali", "Álcali", 1},
                                       {"Lava", "Lava", 1},
                                       {"Ice", "Gelo", 1},
                                       {"Fire", "Fogo", 1},
                                       {"Smoke", "Fumaça", 1},
                                       {"Steam", "Vapor", 1},
                                       {"ToxicGas", "Gás tóxico", 1},
                                       {"Charcoal", "Carvão", 1},
                                       {"Wall", "Parede", 2},
                                       {"Brick", "Tijolo", 2},
                                       {"Metal", "Metal", 2},
                                       {"Rust", "Ferrugem", 2},
                                       {"Glass", "Vidro", 2},
                                       {"Rubber", "Borracha", 2},
                                       {"Basalt", "Basalto", 0},
                                       {"Obsidian", "Obsidiana", 0},
                                       {"MoltenMetal", "Metal fundido", 1},
                                       {"MoltenGlass", "Vidro fundido", 1},
                                       {"Hydrogen", "Hidrogênio", 1},
                                       {"CarbonDioxide", "Dióxido de carbono", 1},
                                       {"Concrete", "Concreto", 2},
                                       {"ReinforcedConcrete", "Concreto armado", 2},
                                       {"Blood", "Sangue", 1}};

const char *materialLabel(int id) {
  const auto &db = MaterialDB::getInstance();
  for (const auto &item : MATERIALS)
    if (db.getId(item.key) == id)
      return item.label;
  return id == 0 ? "Vazio" : "Desconhecido";
}

void tooltip(const char *description) {
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("%s", description);
}

void pixelWindow() {
  const ImVec2 pos = ImGui::GetWindowPos();
  const ImVec2 size = ImGui::GetWindowSize();
  const ImVec2 end(pos.x + size.x, pos.y + size.y);
  ImDrawList *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(ImVec2(pos.x + 4, pos.y), ImVec2(end.x - 4, end.y),
                      IM_COL32(16, 18, 35, 255));
  draw->AddRectFilled(ImVec2(pos.x, pos.y + 4), ImVec2(end.x, end.y - 4),
                      IM_COL32(16, 18, 35, 255));
  draw->AddRectFilled(ImVec2(pos.x + 2, pos.y + 2), ImVec2(end.x - 2, end.y - 2),
                      IM_COL32(83, 86, 122, 255));
  draw->AddRectFilled(ImVec2(pos.x + 5, pos.y + 5), ImVec2(end.x - 5, end.y - 5),
                      IM_COL32(32, 35, 55, 255));
  draw->AddRectFilled(ImVec2(pos.x + 8, pos.y + 5),
                      ImVec2(std::min(end.x - 8, pos.x + 52), pos.y + 8),
                      IM_COL32(117, 213, 173, 255));
  draw->AddRectFilled(ImVec2(end.x - 14, end.y - 9), ImVec2(end.x - 9, end.y - 6),
                      IM_COL32(88, 147, 166, 255));
}

bool pixelButton(const char *label, ImVec2 size = ImVec2(0.0f, 0.0f), bool selected = false) {
  ImDrawList *draw = ImGui::GetWindowDrawList();
  draw->ChannelsSplit(2);
  draw->ChannelsSetCurrent(1);
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
  const bool clicked = ImGui::Button(label, size);
  ImGui::PopStyleColor(3);
  const bool active = ImGui::IsItemActive();
  const bool hovered = ImGui::IsItemHovered();
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  const ImU32 outer = active     ? IM_COL32(123, 165, 158, 255)
                      : selected ? IM_COL32(97, 208, 146, 255)
                      : hovered  ? IM_COL32(110, 191, 206, 255)
                                 : IM_COL32(61, 108, 124, 255);
  const ImU32 fill = active     ? IM_COL32(28, 70, 71, 255)
                     : selected ? IM_COL32(32, 84, 65, 255)
                     : hovered  ? IM_COL32(37, 75, 91, 255)
                                : IM_COL32(29, 48, 63, 255);
  draw->ChannelsSetCurrent(0);
  draw->AddRectFilled(ImVec2(min.x, min.y + 2), ImVec2(max.x, max.y), IM_COL32(7, 15, 25, 255));
  draw->AddRectFilled(min, ImVec2(max.x, max.y - 2), outer);
  draw->AddRectFilled(ImVec2(min.x + 2, min.y + 2), ImVec2(max.x - 2, max.y - 4), fill);
  draw->AddRectFilled(ImVec2(min.x + 5, min.y + 3), ImVec2(max.x - 5, min.y + 5),
                      active ? IM_COL32(45, 113, 95, 255) : IM_COL32(98, 156, 159, 255));
  if (selected)
    draw->AddRectFilled(ImVec2(min.x + 4, max.y - 6), ImVec2(max.x - 4, max.y - 4),
                        IM_COL32(108, 236, 157, 255));
  draw->ChannelsMerge();
  return clicked;
}

void setupStyle() {
  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowRounding = 0.0f;
  style.FrameRounding = 0.0f;
  style.WindowBorderSize = 0.0f;
  style.FrameBorderSize = 2.0f;
  style.ItemSpacing = ImVec2(7, 8);
  style.WindowPadding = ImVec2(12, 12);
  style.FramePadding = ImVec2(7, 5);
  style.ScrollbarSize = 12;
  style.ScrollbarRounding = 0;
  style.GrabRounding = 0;
  style.AntiAliasedLines = false;
  style.AntiAliasedFill = false;
  auto *colors = style.Colors;
  colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.09f, 0.13f, 1.0f);
  colors[ImGuiCol_Button] = ImVec4(0.12f, 0.24f, 0.28f, 1.0f);
  colors[ImGuiCol_ButtonHovered] = ImVec4(0.18f, 0.39f, 0.42f, 1.0f);
  colors[ImGuiCol_ButtonActive] = ImVec4(0.15f, 0.43f, 0.33f, 1.0f);
  colors[ImGuiCol_FrameBg] = ImVec4(0.09f, 0.16f, 0.21f, 1.0f);
  colors[ImGuiCol_Header] = ImVec4(0.13f, 0.37f, 0.30f, 1.0f);
  colors[ImGuiCol_CheckMark] = ImVec4(0.42f, 0.88f, 0.65f, 1.0f);
  colors[ImGuiCol_Text] = ImVec4(.94f, .94f, 1.f, 1);
  colors[ImGuiCol_TextDisabled] = ImVec4(.64f, .68f, .79f, 1);
  colors[ImGuiCol_FrameBg] = ImVec4(.085f, .10f, .17f, 1);
  colors[ImGuiCol_Border] = ImVec4(.33f, .36f, .51f, 1);
  colors[ImGuiCol_SliderGrab] = ImVec4(.50f, .77f, 1.f, 1);
  colors[ImGuiCol_SliderGrabActive] = ImVec4(1.f, .80f, .39f, 1);
}

void setupFont() {
  constexpr const char *paths[] = {
      "assets/fonts/PixelifySans.ttf",
#ifdef _WIN32
      "C:/Windows/Fonts/segoeui.ttf",
      "C:/Windows/Fonts/arial.ttf",
#else
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
#endif
  };
  bool loaded = false;
  for (const char *path : paths) {
    if (!std::filesystem::exists(path))
      continue;
    ImFontConfig config;
    config.OversampleH = 1;
    config.OversampleV = 1;
    config.PixelSnapH = true;
    auto *font = ImGui::GetIO().Fonts->AddFontFromFileTTF(
        path, 20.0f, &config, ImGui::GetIO().Fonts->GetGlyphRangesDefault());
    if (font) {
      loaded = true;
      break;
    }
  }
  if (!loaded)
    ImGui::GetIO().Fonts->AddFontDefault();
  ImGui::SFML::UpdateFontTexture();
  ImGui::SFML::GetFontTexture().setSmooth(false);
}

struct GameAudio {
  bool profileSubmissions = false;
  double submissionMs = 0;
  std::array<sf::SoundBuffer, 3> buffers;
  std::array<sf::Sound, 3> sounds;
  std::array<sf::Clock, 3> cooldowns;
  bool enabled = true;
  float volume = 26.0f;
  unsigned variation = 0;

  GameAudio() {
    constexpr unsigned sampleRate = 44100;
    constexpr float pi = 3.14159265358979323846f;
    for (int effect = 0; effect < 3; ++effect) {
      const float duration = effect == 2 ? 0.63f : effect == 1 ? 0.22f : 0.24f;
      const int count = static_cast<int>(duration * sampleRate);
      std::vector<sf::Int16> samples(static_cast<std::size_t>(count));
      std::uint32_t noise = 0x9e3779b9u + static_cast<std::uint32_t>(effect) * 0x7f4a7c15u;
      float filtered = 0.0f;
      float phase = 0.0f;
      for (int sample = 0; sample < count; ++sample) {
        const float time = static_cast<float>(sample) / sampleRate;
        const float progress = time / duration;
        noise ^= noise << 13;
        noise ^= noise >> 17;
        noise ^= noise << 5;
        const float hiss = (static_cast<float>(noise & 65535u) / 32767.5f) - 1.0f;
        filtered += (hiss - filtered) * (effect == 1 ? 0.075f : 0.026f);
        const float frequency = effect == 0   ? 160.0f * std::exp(-time * 7.0f) + 47.0f
                                : effect == 1 ? 115.0f + 24.0f * std::sin(time * 18.0f)
                                              : 90.0f * std::exp(-time * 5.0f) + 29.0f;
        phase += 2.0f * pi * frequency / sampleRate;
        const float tone = std::sin(phase);
        const float attack = std::min(1.0f, time * (effect == 1 ? 160.0f : 360.0f));
        const float fade = std::min(1.0f, (duration - time) * 90.0f);
        const float decay = std::exp(-time * (effect == 2 ? 6.0f : effect == 1 ? 7.0f : 17.0f));
        float mix = 0.0f;
        if (effect == 0)
          mix = tone * 0.67f + filtered * 0.43f + hiss * 0.055f;
        else if (effect == 1)
          mix = filtered * 0.66f + hiss * 0.09f + tone * 0.10f;
        else
          mix = tone * 0.56f + filtered * 0.66f + hiss * 0.075f * (1.0f - progress);
        samples[static_cast<std::size_t>(sample)] = static_cast<sf::Int16>(
            std::clamp(mix * attack * fade * decay * 17000.0f, -32760.0f, 32760.0f));
      }
      if (buffers[static_cast<std::size_t>(effect)].loadFromSamples(samples.data(), samples.size(),
                                                                    1, sampleRate)) {
        sounds[static_cast<std::size_t>(effect)].setBuffer(
            buffers[static_cast<std::size_t>(effect)]);
        sounds[static_cast<std::size_t>(effect)].setVolume(volume);
      }
    }
  }

  void play(int effect) {
    if (!enabled || effect < 0 || effect >= static_cast<int>(sounds.size()))
      return;
    const std::size_t index = static_cast<std::size_t>(effect);
    if (cooldowns[index].getElapsedTime().asSeconds() < (effect == 2   ? 0.50f
                                                         : effect == 1 ? 0.18f
                                                                       : 0.12f))
      return;
    cooldowns[index].restart();
    const auto submissionStart = profileSubmissions ? std::chrono::steady_clock::now()
                                                    : std::chrono::steady_clock::time_point{};
    sounds[index].setVolume(volume);
    const float pitch = 0.94f + static_cast<float>((variation++ * 17u) % 13u) * 0.01f;
    sounds[index].setPitch(pitch);
    sounds[index].play();
    if (profileSubmissions)
      submissionMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                submissionStart)
                          .count();
  }
};

struct History {
  std::deque<World::Snapshot> undo;
  std::deque<World::Snapshot> redo;

  static void add(std::deque<World::Snapshot> &stack, World::Snapshot snapshot) {
    const std::size_t limit = snapshot.grid.size() > 600000   ? 2
                              : snapshot.grid.size() > 300000 ? 4
                                                              : HISTORY_LIMIT;
    while (stack.size() >= limit)
      stack.pop_front();
    stack.push_back(std::move(snapshot));
  }

  void checkpoint(const World &world) {
    add(undo, world.captureSnapshot());
    redo.clear();
  }

  bool goBack(World &world) {
    if (undo.empty())
      return false;
    add(redo, world.captureSnapshot());
    world.restoreSnapshot(undo.back());
    undo.pop_back();
    return true;
  }

  bool goForward(World &world) {
    if (redo.empty())
      return false;
    add(undo, world.captureSnapshot());
    world.restoreSnapshot(redo.back());
    redo.pop_back();
    return true;
  }
};

struct Preferences {
  std::vector<int> favorites;
  bool tips = true;
  bool showMaterials = false;
  bool showEnvironment = false;
  bool showTools = true;
  int graphicsQuality = 1;
  int temperatureUnit = 0;
  int pressureUnit = 0;
  int speedUnit = 0;
  float toolStrength = 20.f;
  float uiScale = 1.f;
  float sandboxEffectsIntensity = 1.f;
  LaboratoryHud::HotbarState sandbox;
  bool soundEnabled = true;
  float soundVolume = 26.f;
  SimulationTuning tuning;

  void load() {
    std::ifstream file("preferences.ini");
    if (!file)
      return;
    std::string setting;
    std::string rawValue;
    while (file >> setting >> rawValue) {
      char *remaining = nullptr;
      const float numeric = std::strtof(rawValue.c_str(), &remaining);
      if (remaining == rawValue.c_str() || *remaining != '\0' || !std::isfinite(numeric))
        continue;
      if (numeric > 100000.0f || numeric < -100000.0f)
        continue;
      const int value = static_cast<int>(numeric);
      if (setting == "dicas")
        tips = value != 0;
      else if (setting == "graficos")
        graphicsQuality = std::clamp(value, 0, 2);
      else if (setting == "forca_ferramenta")
        toolStrength = std::clamp(numeric, 1.f, 100.f);
      else if (setting == "potencial_eletrico")
        sandbox.volts = std::clamp(numeric, 0.f, 5000.f);
      else if (setting == "polaridade_eletrica")
        sandbox.polarity = value < 0 ? -1 : 1;
      else if (setting == "tipo_ligacao")
        sandbox.connectionType = std::clamp(value, 0, 3);
      else if (setting == "resistencia_ligacao_kn")
        sandbox.connectionStrengthKN = std::clamp(numeric, 1.f, 1000.f);
      else if (setting == "tipo_arma")
        sandbox.weaponKind = std::clamp(value, 0, 2);
      else if (setting == "tipo_objeto")
        sandbox.objectKind = std::clamp(value, 0, SandboxObjects::count() - 1);
      else if (setting == "largura_objeto")
        sandbox.objectWidth = std::clamp(value, 2, 128);
      else if (setting == "altura_objeto")
        sandbox.objectHeight = std::clamp(value, 2, 128);
      else if (setting == "efeitos_sandbox")
        sandboxEffectsIntensity = std::clamp(numeric, 0.f, 1.f);
      else if (setting == "escala_interface")
        uiScale = std::clamp(numeric, 1.f, 1.5f);
      else if (setting == "som_ativo")
        soundEnabled = value != 0;
      else if (setting == "volume_som")
        soundVolume = std::clamp(numeric, 0.f, 70.f);
      else if (setting == "materiais")
        showMaterials = value != 0;
      else if (setting == "ambiente")
        showEnvironment = value != 0;
      else if (setting == "ferramentas")
        showTools = value != 0;
      else if (setting == "temp_unidade")
        temperatureUnit = std::clamp(value, 0, 2);
      else if (setting == "pressao_unidade")
        pressureUnit = std::clamp(value, 0, 2);
      else if (setting == "velocidade_unidade")
        speedUnit = std::clamp(value, 0, 1);
      else if (setting == "tempo_simulacao")
        tuning.speed = numeric;
      else if (setting == "gravidade_simulacao")
        tuning.gravity = numeric;
      else if (setting == "frequencia_motor")
        tuning.physicsHz = value;
      else if (setting == "passos_maximos")
        tuning.maxUpdatesPerFrame = value;
      else if (setting == "orcamento_motor_ms")
        tuning.frameBudgetMs = numeric;
      else if (setting == "limite_fps")
        tuning.fpsLimit = value;
      else if (setting == "sincronizacao_vertical")
        tuning.verticalSync = value != 0;
      else if (setting == "halo_calor")
        tuning.heatGlow = value != 0;
      else if (setting == "intensidade_luz")
        tuning.lightStrength = numeric;
      else if (setting == "favorito" && value > 0 && value < 256 &&
               MaterialDB::getInstance().getMaterial(value).id == value)
        favorites.push_back(value);
    }
    std::sort(favorites.begin(), favorites.end());
    favorites.erase(std::unique(favorites.begin(), favorites.end()), favorites.end());
    tuning.sanitize();
  }

  void save() const {
    std::ofstream file("preferences.ini", std::ios::trunc);
    if (!file)
      return;
    file << "dicas " << static_cast<int>(tips) << '\n';
    file << "graficos " << graphicsQuality << '\n';
    file << "materiais " << showMaterials << '\n';
    file << "ambiente " << showEnvironment << '\n';
    file << "ferramentas " << showTools << '\n';
    file << "temp_unidade " << temperatureUnit << '\n';
    file << "pressao_unidade " << pressureUnit << '\n';
    file << "velocidade_unidade " << speedUnit << '\n';
    file << "forca_ferramenta " << toolStrength << '\n';
    file << "potencial_eletrico " << sandbox.volts << '\n'
         << "polaridade_eletrica " << sandbox.polarity << '\n';
    file << "tipo_ligacao " << sandbox.connectionType << '\n'
         << "resistencia_ligacao_kn " << sandbox.connectionStrengthKN << '\n';
    file << "tipo_arma " << sandbox.weaponKind << '\n';
    file << "tipo_objeto " << sandbox.objectKind << '\n'
         << "largura_objeto " << sandbox.objectWidth << '\n'
         << "altura_objeto " << sandbox.objectHeight << '\n';
    file << "efeitos_sandbox " << sandboxEffectsIntensity << '\n';
    file << "escala_interface " << uiScale << '\n';
    file << "som_ativo " << soundEnabled << '\n' << "volume_som " << soundVolume << '\n';
    file << "tempo_simulacao " << tuning.speed << '\n';
    file << "gravidade_simulacao " << tuning.gravity << '\n';
    file << "frequencia_motor " << tuning.physicsHz << '\n';
    file << "passos_maximos " << tuning.maxUpdatesPerFrame << '\n';
    file << "orcamento_motor_ms " << tuning.frameBudgetMs << '\n';
    file << "limite_fps " << tuning.fpsLimit << '\n';
    file << "sincronizacao_vertical " << tuning.verticalSync << '\n';
    file << "halo_calor " << tuning.heatGlow << '\n';
    file << "intensidade_luz " << tuning.lightStrength << '\n';
    for (int id : favorites)
      file << "favorito " << id << '\n';
  }

  bool isFavorite(int id) const {
    return std::find(favorites.begin(), favorites.end(), id) != favorites.end();
  }

  void toggleFavorite(int id) {
    const auto found = std::find(favorites.begin(), favorites.end(), id);
    if (found == favorites.end())
      favorites.push_back(id);
    else
      favorites.erase(found);
    save();
  }
};

sf::Vector2f originFor(sf::Vector2u size, float panel, float zoom, sf::Vector2f pan,
                       const World &world) {
  const float area = std::max(1.0f, static_cast<float>(size.x) - panel);
  const float horizontal = area / world.getWidth();
  const float vertical = static_cast<float>(size.y) / world.getHeight();
  const float scale = std::max(0.05f, fillCanvas ? std::max(horizontal, vertical)
                                                 : std::min(horizontal, vertical)) *
                      zoom;
  const float verticalOrigin =
      fillCanvas ? static_cast<float>(size.y) * 0.72f - world.getGroundLevel() * scale
                 : static_cast<float>(size.y) * 0.5f - world.getHeight() * scale * 0.5f;
  return sf::Vector2f(panel + area * 0.5f - world.getWidth() * scale * 0.5f + pan.x,
                      verticalOrigin + pan.y);
}

float scaleFor(sf::Vector2u size, float panel, float zoom, const World &world) {
  const float horizontal = std::max(1.0f, static_cast<float>(size.x) - panel) / world.getWidth();
  const float vertical = static_cast<float>(size.y) / world.getHeight();
  return std::max(0.05f,
                  fillCanvas ? std::max(horizontal, vertical) : std::min(horizontal, vertical)) *
         zoom;
}

sf::Vector2i worldAt(sf::Vector2i pointer, sf::Vector2u size, float panel, float zoom,
                     sf::Vector2f pan, const World &world) {
  const auto origin = originFor(size, panel, zoom, pan, world);
  const float scale = scaleFor(size, panel, zoom, world);
  return sf::Vector2i(static_cast<int>(std::floor((pointer.x - origin.x) / scale)),
                      static_cast<int>(std::floor((pointer.y - origin.y) / scale)));
}

bool overCanvas(sf::Vector2i pointer, sf::Vector2u size, float panel, float zoom, sf::Vector2f pan,
                const World &world) {
  if (pointer.x < panel || pointer.x >= static_cast<int>(size.x) || pointer.y < 0 ||
      pointer.y >= static_cast<int>(size.y))
    return false;
  const auto cell = worldAt(pointer, size, panel, zoom, pan, world);
  return cell.x >= 0 && cell.y >= 0 && cell.x < world.getWidth() && cell.y < world.getHeight();
}

void zoomAt(float delta, sf::Vector2i pointer, sf::Vector2u size, float panel, float &zoom,
            sf::Vector2f &pan, const World &world) {
  const float next = std::clamp(zoom * std::pow(1.14f, delta), 0.45f, 12.0f);
  if (next == zoom)
    return;
  const auto before = originFor(size, panel, zoom, pan, world);
  const float ratio = next / zoom;
  const sf::Vector2f desired(pointer.x - (pointer.x - before.x) * ratio,
                             pointer.y - (pointer.y - before.y) * ratio);
  zoom = next;
  const auto after = originFor(size, panel, zoom, pan, world);
  pan.x += desired.x - after.x;
  pan.y += desired.y - after.y;
}

void paintStroke(World &world, sf::Vector2i start, sf::Vector2i end, int radius, int material,
                 int tool, float intensity) {
  const int left = std::max(0, std::min(start.x, end.x) - radius);
  const int right = std::min(world.getWidth() - 1, std::max(start.x, end.x) + radius);
  const int top = std::max(0, std::min(start.y, end.y) - radius);
  const int bottom = std::min(world.getHeight() - 1, std::max(start.y, end.y) + radius);
  const float dx = static_cast<float>(end.x - start.x);
  const float dy = static_cast<float>(end.y - start.y);
  const float lengthSquared = dx * dx + dy * dy;
  for (int y = top; y <= bottom; ++y) {
    for (int x = left; x <= right; ++x) {
      const float projection =
          lengthSquared > 0.0f
              ? std::clamp(((x - start.x) * dx + (y - start.y) * dy) / lengthSquared, 0.0f, 1.0f)
              : 0.0f;
      const float distanceX = x - (start.x + projection * dx);
      const float distanceY = y - (start.y + projection * dy);
      if (distanceX * distanceX + distanceY * distanceY <= radius * radius) {
        if (tool == 0 || tool == 3)
          world.setParticle(x, y, tool == 3 ? 0 : material);
        else
          world.changeTemperature(
              x, y,
              (tool == 1 ? 1.0f : -1.0f) * intensity *
                  (1.0f - 0.35f * std::sqrt(distanceX * distanceX + distanceY * distanceY) /
                              std::max(1, radius)));
      }
    }
  }
}

#ifdef _WIN32
std::optional<std::filesystem::path> chooseFile(sf::RenderWindow &window, bool save) {
  std::array<wchar_t, 32768> filename{};
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = window.getSystemHandle();
  dialog.lpstrFilter = L"Laboratorio Matterbloom (*.mbw)\0*.mbw\0Todos os arquivos (*.*)\0*.*\0";
  dialog.lpstrFile = filename.data();
  dialog.nMaxFile = static_cast<DWORD>(filename.size());
  dialog.lpstrDefExt = L"mbw";
  dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST |
                 (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  if (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))
    return std::filesystem::path(filename.data());
  return std::nullopt;
}
#endif
}

namespace {
using ProfileClock = std::chrono::steady_clock;
double profileMilliseconds(ProfileClock::time_point begin, ProfileClock::time_point end) {
  return std::chrono::duration<double, std::milli>(end - begin).count();
}
void arrangeNativeBenchmark(World &world, int scene, std::uint32_t seed) {
  std::srand(seed);
  auto &db = MaterialDB::getInstance();
  if (scene == 10) {
    world.createPhysicsExperiment(6, seed);
    return;
  }
  if (scene == 9) {
    world.createPhysicsExperiment(5, seed);
    return;
  }
  if (scene == 8) {
    world.createPhysicsExperiment(4, seed);
    return;
  }
  if (scene == 7) {
    world.createPhysicsExperiment(3, seed);
    return;
  }
  if (scene <= 2) {
    world.createPhysicsExperiment(scene, seed);
    return;
  }
  world.createLaboratory(seed);
  if (scene == 11)
    return;
  if (scene == 12) {
    const int w = world.getWidth(), h = world.getHeight();
    if (!world.spawnHuman(w / 2 - 30, h - 100) || !world.spawnHuman(w / 2 + 30, h - 100) ||
        !world.spawnHuman(w / 2 + 90, h - 52))
      throw std::runtime_error("Unable to arrange anatomical benchmark");
    for (const auto item : {std::pair<SandboxObjects::Kind, Construction::Point>{
                                SandboxObjects::Kind::Crate, {w / 2 - 110, h - 50}},
                            {SandboxObjects::Kind::Chair, {w / 2 + 130, h - 45}},
                            {SandboxObjects::Kind::Bottle, {w / 2 - 80, h - 55}}}) {
      const auto stamp = SandboxObjects::makeStamp(item.first);
      if (!Construction::pasteAtomic(world, stamp, item.second))
        throw std::runtime_error("Unable to arrange object benchmark");
    }
    world.electrify(w / 2 + 30, h - 85, 10, 1200);
    return;
  }
  if (scene == 6)
    world.resize(96, 96);
  const int width = world.getWidth(), height = world.getHeight();
  auto fixed = [&](int x, int y) {
    world.setParticle(x, y, db.getId("Wall"));
    world.getParticleRef(x, y).anchored = true;
  };
  if (scene == 3) {
    const int left = width / 2 - 96, top = height / 4;
    for (int y = top; y < top + 192; ++y)
      for (int x = left; x < left + 192; ++x) {
        world.setParticle(x, y, db.getId("Metal"));
        world.getParticleRef(x, y).anchored = true;
      }
  } else if (scene == 4) {
    const int tankWidth = std::min(72, (width - 40) / 5);
    const int tankHeight = std::min(96, height / 3);
    const int start = (width - tankWidth * 5) / 2;
    const int top = height / 3, bottom = top + tankHeight;
    const char *liquids[] = {"Water", "Oil", "Resin", "Lava", "Acid"};
    for (int tank = 0; tank < 5; ++tank) {
      const int left = start + tank * tankWidth, right = left + tankWidth - 2;
      const int divider = (left + right) / 2;
      for (int x = left; x <= right; ++x)
        fixed(x, bottom);
      for (int y = top; y < bottom; ++y) {
        fixed(left, y);
        fixed(right, y);
        if (y < bottom - 6)
          fixed(divider, y);
      }
      for (int y = top + 8; y < bottom; ++y)
        for (int x = left + 1; x < divider; ++x)
          world.setParticle(x, y, db.getId(liquids[tank]));
    }
  } else if (scene == 6) {
    const int left = width / 2 - 48, top = height / 2 - 48;
    for (int x = 8; x < 88; ++x)
      fixed(left + x, top + 85);
    for (int y = 62; y < 85; ++y)
      for (int x = 22; x < 60; ++x)
        world.setParticle(left + x, top + y, db.getId("Lava"));
    for (int y = 45; y < 62; ++y)
      for (int x = 32; x < 52; ++x)
        world.setParticle(left + x, top + y, db.getId("Ice"));
  } else {
    for (int y = height / 3; y < height / 2; ++y)
      for (int x = width / 4; x < width * 3 / 4; ++x)
        world.setParticle(x, y, db.getId("Water"));
  }
}
void fragmentNativeBenchmark(World &world) {
  const int left = world.getWidth() / 2 - 96, top = world.getHeight() / 4;
  for (int y = 0; y < 192; ++y)
    for (int x = 0; x < 192; ++x) {
      if ((x & 1) || (y & 1))
        world.setParticle(left + x, top + y, 0);
      else
        world.getParticleRef(left + x, top + y).anchored = false;
    }
}
void writeNativeProfileHeader(std::ostream &file) {
  file << "scene,width,height,seed,hz,speed,quality,clock_mode,frame,physical_steps,sim_seconds,"
          "input_ui_ms,edit_ms,simulation_ms,render_cpu_ms,imgui_draw_ms,display_ms,"
          "audio_submission_ms,frame_ms,fps,pending_seconds,environment_ms,structures_ms,"
          "transport_ms,fields_ms,wind_ms,electric_ms,curing_ms,anatomy_ms,projectile_ms,gas_ms,"
          "liquid_ms,cells_ms,liquid_cells,liquid_volume,"
          "liquid_substeps,pressure_iterations,liquid_preparation_ms,liquid_pressure_ms,"
          "liquid_advection_ms,liquid_capacity_ms,liquid_capacity_visits,liquid_max_velocity,"
          "rigid_bodies,dynamic_shapes,static_shapes,geometry_rebuilds,rejected_steps,"
          "rigid_sync_ms,rigid_solver_ms,rigid_raster_ms,rigid_refresh_ms,rigid_split_ms,"
          "rigid_create_ms,rigid_discover_ms,rigid_terrain_ms,rigid_matching_ms,"
          "rigid_displacement_ms,rigid_fragments_created,rigid_matching_visits,"
          "render_background_ms,render_surfaces_ms,render_pixels_ms,render_upload_ms,"
          "render_draw_ms,render_total_ms,detailed_available,render_cache_hit,"
          "shader_active,shader_upload_ms,shader_light_ms,shader_scene_ms,shader_shade_ms,shader_"
          "draw_ms,shader_upload_bytes,raster_constraints,"
          "gpu_physics_supported,gpu_pressure_solves,gpu_pressure_failures,gpu_pressure_total_ms,"
          "gpu_pressure_packing_ms,gpu_pressure_upload_ms,gpu_pressure_compute_wait_ms,gpu_"
          "pressure_readback_ms,gpu_pressure_last_residual,gpu_pressure_buffer_bytes\n";
}
void writeNativeProfile(std::ostream &file, const World &world, int scene, int frame,
                        std::uint64_t steps, double inputUi, double edit, double simulation,
                        double render, double imgui, double display, double audio, double total,
                        double debt, bool wallClock = false) {
  const auto &step = world.getStepTimings();
  const auto &liquid = world.getLiquidSolver().stats();
  const auto &rigid = world.getRigidBodies().stats();
  file << std::fixed << std::setprecision(6) << scene << ',' << world.getWidth() << ','
       << world.getHeight() << ",61347,60,1,2,"
       << (wallClock ? "wallclock_1x" : "fixed_step_throughput") << ',' << frame << ',' << steps
       << ',' << world.elapsedTime << ',' << inputUi << ',' << edit << ',' << simulation << ','
       << render << ',' << imgui << ',' << display << ',' << audio << ',' << total << ','
       << (total > 0 ? 1000.0 / total : 0) << ',' << debt << ',' << step.environmentMs << ','
       << step.structuresMs << ',' << step.transportMs << ',' << step.fieldsMs << ',' << step.windMs
       << ',' << step.electricMs << ',' << step.curingMs << ',' << step.anatomyMs << ','
       << step.projectileMs << ',';
#ifndef MATTERBLOOM_LEGACY_PROFILE
  file << step.gasMs << ',' << step.liquidMs << ',' << step.cellsMs << ',';
#else
  file << "nan,nan,nan,";
#endif
  file << liquid.activeCells << ',' << liquid.totalVolume << ',' << liquid.substeps << ','
       << liquid.pressureIterations << ',';
#ifndef MATTERBLOOM_LEGACY_PROFILE
  file << liquid.preparationMs << ',' << liquid.pressureMs << ',' << liquid.advectionMs << ','
       << liquid.capacityMs << ',' << liquid.capacityVisits << ',' << liquid.maxVelocity << ',';
#else
  file << "nan,nan,nan,nan,nan,nan,";
#endif
  file << rigid.bodies << ',' << rigid.dynamicShapes << ',' << rigid.staticShapes << ','
       << rigid.geometryRebuilds << ',' << rigid.rejectedSteps << ',' << rigid.synchronizeMs << ','
       << rigid.solverMs << ',' << rigid.rasterMs << ',';
#ifndef MATTERBLOOM_LEGACY_PROFILE
  const auto &draw = world.getRenderTimings();
  const auto &effects = world.getEffectsStats();
  file << rigid.refreshMs << ',' << rigid.splitMs << ',' << rigid.createMs << ','
       << rigid.discoverMs << ',' << rigid.terrainMs << ',' << rigid.matchingMs << ','
       << rigid.displacementMs << ',' << rigid.fragmentsCreated << ',' << rigid.matchingVisits
       << ',' << draw.backgroundMs << ',' << draw.surfacesMs << ',' << draw.pixelsMs << ','
       << draw.uploadMs << ',' << draw.drawMs << ',' << draw.totalMs << ",1," << draw.reusedTexture
       << ',' << effects.active << ',' << effects.uploadMs << ',' << effects.lightMs << ','
       << effects.sceneMs << ',' << effects.shadeMs << ',' << effects.drawMs << ','
       << effects.uploadBytes << ',' << rigid.rasterConstraints;
  const auto &compute = world.getLiquidSolver().computeStats();
  file << ',' << compute.supported << ',' << compute.gpuSolves << ',' << compute.failures << ','
       << liquid.gpuPressureMs << ',' << liquid.gpuPackingMs << ',' << liquid.gpuUploadMs << ','
       << liquid.gpuComputeWaitMs << ',' << liquid.gpuReadbackMs << ',' << compute.relativeResidual
       << ',' << compute.bufferBytes << '\n';
#else
  file << "nan,nan,nan,nan,nan,nan,nan,nan,nan,nan,nan,nan,nan,nan,nan,0,0,0,nan,nan,nan,nan,nan,"
          "nan,nan\n";
#endif
}
}

int main(int argc, char **argv) {
  const bool settingsUiCheck = argc == 2 && std::string(argv[1]) == "--settings-check";
  const bool humanUseCheck = argc == 2 && std::string(argv[1]) == "--human-use-check";
  const bool objectsUiCheck =
      humanUseCheck || (argc == 2 && std::string(argv[1]) == "--objects-check");
  const bool laboratoryUiCheck = settingsUiCheck || objectsUiCheck ||
                                 (argc == 2 && std::string(argv[1]) == "--laboratory-ui-check");
  const bool benchmarkRealTime = argc > 1 && std::string(argv[1]) == "--physics-realtime-benchmark";
  const bool benchmarkRequested =
      benchmarkRealTime || (argc > 1 && std::string(argv[1]) == "--physics-benchmark");
  const bool physicsBenchmark = benchmarkRequested && argc == 5;
  if (benchmarkRequested && !physicsBenchmark)
    return 2;
  int benchmarkScene = 0, benchmarkWidth = 512, benchmarkHeight = 512, benchmarkSamples = 0;
  if (physicsBenchmark) {
    try {
      std::size_t consumed = 0;
      benchmarkScene = std::stoi(argv[2], &consumed);
      if (consumed != std::string(argv[2]).size() || benchmarkScene < 0 || benchmarkScene > 12 ||
          benchmarkScene == 6)
        return 2;
      const std::string size = argv[3];
      if (size == "512" || size == "512x512") {
        benchmarkWidth = 512;
        benchmarkHeight = 512;
      } else if (size == "1024" || size == "1024x768") {
        benchmarkWidth = 1024;
        benchmarkHeight = 768;
      } else
        return 2;
      benchmarkSamples = std::stoi(argv[4], &consumed);
      if (consumed != std::string(argv[4]).size() || benchmarkSamples < 1 ||
          benchmarkSamples > 100000)
        return 2;
    } catch (const std::exception &) {
      return 2;
    }
  }
  int physicsScene = -1;
  const bool physicsCheck = argc == 3 && std::string(argv[1]) == "--physics-check";
  if (argc == 3 && (physicsCheck || std::string(argv[1]) == "--physics-scene")) {
    const std::string choice = argv[2];
    if (choice == "10")
      physicsScene = 10;
    else {
      if (choice.size() != 1 || choice[0] < '0' || choice[0] > '9')
        return 2;
      physicsScene = choice[0] - '0';
    }
  }
  const std::uint64_t physicsCheckSteps = physicsScene == 6 ? 360 : physicsScene >= 8 ? 180 : 120;
  std::srand(1);
  sf::RenderWindow window(sf::VideoMode(INITIAL_WIDTH, INITIAL_HEIGHT), "Matterbloom 1.1.0",
                          sf::Style::Default);
  sf::Image appIcon;
  if (appIcon.loadFromFile("assets/icons/matterbloom.png"))
    window.setIcon(appIcon.getSize().x, appIcon.getSize().y, appIcon.getPixelsPtr());
  ImGui::SFML::Init(window);
  if (laboratoryUiCheck)
    ImGui::GetIO().IniFilename = nullptr;
  setupStyle();
  setupFont();
  GameAudio audio;
  PhysicalAudio physicalAudio;

  if (argc == 2 && std::string(argv[1]) == "--app-icon-check") {
    bool passed = appIcon.getSize() == sf::Vector2u(64, 64);
#ifdef _WIN32
    const HMODULE module = GetModuleHandleW(nullptr);
    passed = passed && FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(14)) != nullptr;
    for (int size : {16, 32, 48, 64, 128, 256}) {
      HICON icon =
          static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, 0));
      ICONINFO info{};
      BITMAP bitmap{};
      const bool loaded = icon && GetIconInfo(icon, &info) &&
                          GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap) != 0;
      passed = passed && loaded && bitmap.bmWidth == size && bitmap.bmHeight == size;
      if (info.hbmColor)
        DeleteObject(info.hbmColor);
      if (info.hbmMask)
        DeleteObject(info.hbmMask);
      if (icon)
        DestroyIcon(icon);
    }
    passed = passed && SendMessageW(window.getSystemHandle(), WM_GETICON, ICON_SMALL, 0) != 0 &&
             SendMessageW(window.getSystemHandle(), WM_GETICON, ICON_BIG, 0) != 0;
#endif
    std::cout << "App pixel icon: runtime and embedded sizes passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }

  auto &db = MaterialDB::getInstance();
  db.loadMaterials("materials.json");
  db.loadReactions("reactions.json");
  if (db.getMaterialCount() < 10) {
    ImGui::SFML::Shutdown();
    return 1;
  }
  if (argc == 2 && std::string(argv[1]) == "--work-budget-check") {
    int result = 0;
    try {
      CanonicalStepValidation::run(std::cout);
    } catch (const std::exception &error) {
      std::cerr << error.what() << '\n';
      result = 5;
    }
    ImGui::SFML::Shutdown();
    return result;
  }
  if (argc == 2 && std::string(argv[1]) == "--fracture-frame-check") {
    std::filesystem::create_directories("build-evidence");
    World check(128, 96);
    check.createLaboratory(719);
    const auto &metal = db.getMaterial("Metal");
    const float strength =
        std::max(.24f, .32f + metal.pressureResistance * .72f + metal.cohesion * .58f);
    for (int y = 0; y < 6; ++y)
      for (int x = 0; x < 8; ++x) {
        check.setParticle(20 + x, 20 + y, metal.id);
        auto &p = check.getParticleRef(20 + x, 20 + y);
        p.age = 1 + y * 8 + x;
        p.assemblyId = 1;
        p.partId = 1;
        p.damage = .39f * strength;
      }
    auto stamp = Construction::copyRegion(check, {20, 20}, {27, 25});
    Construction::rotateClockwise(stamp);
    bool passed = Construction::pasteAtomic(check, stamp, {50, 20});
    const auto clone =
        check.getParticle(50 + stamp.cells.front().x, 20 + stamp.cells.front().y).assemblyId;
    for (int y = 0; y < 96; ++y)
      for (int x = 0; x < 128; ++x)
        if (check.getParticle(x, y).assemblyId)
          check.getParticleRef(x, y).damage = .65f * strength;
    auto groups = [](const World &world, std::uint32_t id) {
      std::vector<std::vector<int>> result;
      const auto snapshot = world.captureSnapshot();
      for (const auto &body : snapshot.rigidBodies) {
        std::vector<int> cells;
        for (const auto &cell : body.cells)
          if (cell.particle.assemblyId == id)
            cells.push_back(cell.particle.age);
        if (!cells.empty()) {
          std::sort(cells.begin(), cells.end());
          result.push_back(std::move(cells));
        }
      }
      std::sort(result.begin(), result.end());
      return result;
    };
    const auto original = groups(check, 1), copied = groups(check, clone);
    passed = clone != 1 && original.size() > 1 && original == copied && passed;
    passed = check.save("build-evidence/fracture-frame-native.mbw") && passed;
    World loaded(64, 64);
    passed = loaded.load("build-evidence/fracture-frame-native.mbw") && passed;
    passed = groups(loaded, 1) == original && groups(loaded, clone) == original && passed;
    window.setSize({1280, 720});
    window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
    const std::array<sf::Color, 10> colors{{{62, 191, 170},
                                            {236, 165, 83},
                                            {98, 149, 224},
                                            {194, 121, 198},
                                            {207, 204, 99},
                                            {95, 185, 112},
                                            {219, 112, 113},
                                            {114, 207, 216},
                                            {179, 155, 111},
                                            {147, 134, 225}}};
    for (int y = 0; y < 96; ++y)
      for (int x = 0; x < 128; ++x) {
        const auto p = check.getParticle(x, y);
        if (!p.assemblyId)
          continue;
        for (std::size_t i = 0; i < original.size(); ++i)
          if (std::binary_search(original[i].begin(), original[i].end(), p.age))
            check.getParticleRef(x, y).color = colors[i % colors.size()];
      }
    check.setScale(16, 16);
    check.setPosition(-80, -160);
    check.setGraphicsQuality(2);
    window.clear(sf::Color(12, 15, 19));
    check.render(window);
    sf::Font font;
    passed = font.loadFromFile("assets/fonts/PixelifySans.ttf") && passed;
    sf::Text left("Original: " + std::to_string(original.size()) + " partes", font, 24);
    left.setPosition(210, 90);
    window.draw(left);
    sf::Text right("Copia girada: mesmo padrao", font, 24);
    right.setPosition(680, 90);
    window.draw(right);
    sf::Text legend("Cores diagnosticas por fragmento", font, 20);
    legend.setPosition(210, 350);
    window.draw(legend);
    sf::Texture picture;
    passed = picture.create(1280, 720) && passed;
    picture.update(window);
    passed = picture.copyToImage().saveToFile("build-evidence/fracture-frame-native.png") && passed;
    std::cout << "Native fracture frame original=" << original.size() << " clone=" << copied.size()
              << " save15 passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--prefab-impact-check") {
    std::filesystem::create_directories("build-evidence");
    bool passed = db.getMaterial("Glass").impactYieldSpeed == 3 &&
                  db.getMaterial("Wood").impactToughness == 320;
    {
      std::array<std::unique_ptr<World>, 3> scenes;
      std::array<World::Snapshot, 3> initial;
      for (int i = 0; i < 3; ++i) {
        scenes[i] = std::make_unique<World>(128, 160);
        passed = PrefabImpactValidation::arrange(*scenes[i],
                                                 i == 2 ? SandboxObjects::Kind::Table
                                                        : SandboxObjects::Kind::Bottle,
                                                 i == 0   ? 4
                                                 : i == 1 ? 40
                                                          : 0,
                                                 i == 2) &&
                 passed;
        initial[i] = scenes[i]->captureSnapshot();
        scenes[i]->setScale(3, 3);
        scenes[i]->setPosition(float(32 + i * 416), 90);
        scenes[i]->setGraphicsQuality(2);
      }
      window.setSize({1280, 720});
      window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
      sf::Font font;
      passed = font.loadFromFile("assets/fonts/PixelifySans.ttf") && passed;
      const char *labels[] = {"Queda leve: 0,32 m", "Queda forte: 3,20 m", "Mesa + carga de metal"};
      for (int tick = 0; tick <= 180; ++tick) {
        if (tick)
          for (auto &scene : scenes)
            scene->update(World::fixedTimeStep());
        if (tick != 0 && tick != 30 && tick != 180)
          continue;
        window.clear(sf::Color(12, 15, 19));
        for (int i = 0; i < 3; ++i) {
          scenes[i]->render(window);
          sf::Text label(labels[i], font, 20);
          label.setPosition(float(32 + i * 416), 35);
          window.draw(label);
        }
        sf::Texture picture;
        passed = picture.create(1280, 720) && passed;
        picture.update(window);
        passed = picture.copyToImage().saveToFile("build-evidence/prefab-impact-step-" +
                                                  std::to_string(tick) + ".png") &&
                 passed;
      }
      for (int i = 0; i < 3; ++i) {
        const auto pieces = PrefabImpactValidation::pieces(*scenes[i]);
        const double damage = PrefabImpactValidation::damage(*scenes[i]);
        passed = PrefabImpactValidation::conserved(*scenes[i], initial[i]) && passed;
        passed = (i == 1 ? pieces > 1 : pieces == 1 && damage == 0) && passed;
        std::cout << "Native impact scene=" << i << " pieces=" << pieces << " damage=" << damage
                  << '\n';
      }
    }
    const std::string path = "build-evidence/invalid-impact-materials.json";
    {
      std::ofstream file(path);
      file << R"([{"id":4,"name":"Wood","impactYieldSpeed":"invalid","impactToughness":-2}])";
    }
    db.loadMaterials(path);
    passed = db.getMaterial("Wood").impactYieldSpeed == 3 &&
             db.getMaterial("Wood").impactToughness == 320 && passed;
    db.loadMaterials("materials.json");
    db.loadReactions("reactions.json");
    std::cout << "Native impact, conservation and material validation passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--prefab-check") {
    std::filesystem::create_directories("build-evidence");
    World check(128, 96);
    check.createLaboratory(719);
    check.setGravityScale(0);
    int x = 12;
    bool passed = true;
    for (const auto kind : {SandboxObjects::Kind::Bottle, SandboxObjects::Kind::Vase,
                            SandboxObjects::Kind::Hammer, SandboxObjects::Kind::Table}) {
      const auto stamp = SandboxObjects::makeStamp(kind);
      passed = Construction::pasteAtomic(check, stamp, {x, 60 - stamp.height}) && passed;
      x += stamp.width + 8;
    }
    check.update(World::fixedTimeStep());
    passed =
        passed && check.getRigidBodies().bodyCount() == 5 && check.getAnatomy().states().empty();
    std::cout << "Prefab paste=" << passed << " bodies=" << check.getRigidBodies().bodyCount()
              << " humans=" << check.getAnatomy().states().size() << '\n';
    for (const auto size :
         {sf::Vector2u(1280, 720), sf::Vector2u(1920, 1080), sf::Vector2u(960, 640)}) {
      window.setSize(size);
      window.setView(sf::View(sf::FloatRect(0, 0, float(size.x), float(size.y))));
      const float scale = std::floor(std::min(float(size.x) / 128, float(size.y) / 96));
      check.setScale(scale, scale);
      check.setPosition((size.x - 128 * scale) * .5f, (size.y - 96 * scale) * .5f);
      for (int quality : {0, 2}) {
        check.setGraphicsQuality(quality);
        window.clear(sf::Color(12, 15, 19));
        check.render(window);
        sf::Texture picture;
        passed = picture.create(size.x, size.y) && passed;
        picture.update(window);
        passed =
            picture.copyToImage().saveToFile("build-evidence/prefabs-" + std::to_string(size.x) +
                                             "-q" + std::to_string(quality) + ".png") &&
            passed;
      }
    }
    std::cout << "Native prefabs: four bodies, materials, render sizes passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--sandbox-check") {
    World check(128, 96);
    bool passed = validateSandbox(check, "build-tests/sandbox-native.mbw", std::cout);
    check.setScale(6, 6);
    check.setPosition(80, 55);
    check.setGraphicsQuality(2);
    window.clear(sf::Color(12, 15, 19));
    check.render(window);
    SandboxEffects effects;
    effects.draw(window, check.getParticles(), 128, 96, check.getWindField(),
                 check.getElectricity(), check.getSpritePosition(), 6, check.elapsedTime, 1, true,
                 &check.getRigidBodies().connectionViews(), &check.getProjectileSystem());
    passed = passed && effects.stats().windStrokes > 0 && effects.stats().electricStrokes > 0 &&
             effects.stats().connectionSegments > 0;
    sf::Texture picture;
    if (!picture.create(window.getSize().x, window.getSize().y))
      passed = false;
    else {
      picture.update(window);
      passed = picture.copyToImage().saveToFile("build-tests/sandbox-native.png") && passed;
    }
    std::cout << "Sandbox pixels wind=" << effects.stats().windStrokes
              << " electric=" << effects.stats().electricStrokes
              << " joints=" << effects.stats().connectionSegments << " passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--workbench-check") {
    World check(64, 64);
    check.createLaboratory(718);
    check.setScale(8, 8);
    check.setPosition(240, 80);
    check.setGraphicsQuality(2);
    window.clear(sf::Color(12, 15, 19));
    check.render(window);
    sf::Texture emptyPicture;
    if (!emptyPicture.create(window.getSize().x, window.getSize().y))
      return 3;
    emptyPicture.update(window);
    const auto emptyPixel = emptyPicture.copyToImage().getPixel(340, 196);
    const int stone = db.getId("Stone");
    const auto points =
        Construction::shapeCells(Construction::Shape::Rectangle, {12, 14}, {24, 30}, false, 1);
    bool passed = Construction::paintAtomic(check, points, stone);
    auto copy = Construction::copyRegion(check, {12, 14}, {24, 30});
    Construction::rotateClockwise(copy);
    History history;
    history.checkpoint(check);
    passed = passed && copy.width == 17 && copy.height == 13 &&
             Construction::pasteAtomic(check, copy, {34, 14});
    passed = passed && check.getParticle(34, 14).matId == stone && history.goBack(check) &&
             check.getParticle(34, 14).matId == 0;
    passed = passed && history.goForward(check) && check.getParticle(34, 14).matId == stone;
    std::string audioReport;
    passed = passed && PhysicalAudio::verifySynthesis(&audioReport);
    physicalAudio.setEnabled(false);
    physicalAudio.update(check, .016f, false);
    passed =
        passed && physicalAudio.stats().submitted == 0 && physicalAudio.stats().activeVoices == 0;
    check.setScale(8, 8);
    check.setPosition(240, 80);
    check.setGraphicsQuality(2);
    window.clear(sf::Color(12, 15, 19));
    check.render(window);
    sf::Texture picture;
    passed = passed && picture.create(window.getSize().x, window.getSize().y);
    if (passed) {
      picture.update(window);
      const auto pixels = picture.copyToImage();
      passed = pixels.getPixel(340, 196) != emptyPixel &&
               pixels.saveToFile("workbench-construction.png");
    }
    std::cout << "Workbench shapes/copy/rotation/atomic paste/undo/redo=" << passed
              << " audio=" << audioReport << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--multiphase-check") {
    World check(128, 96);
    check.createLaboratory(719);
    check.setGravityScale(1);
    const LiquidMixture mixture(db);
    const int water = db.getId("Water"), wall = db.getId("Wall");
    const std::array<int, 3> others = {db.getId("Oil"), db.getId("Mud"), db.getId("Resin")};
    for (int sample = 0; sample < 3; ++sample) {
      const int left = 12 + sample * 36, right = left + 26;
      for (int x = left; x <= right; ++x)
        for (int y : {18, 80}) {
          check.setParticle(x, y, wall);
          check.getParticleRef(x, y).anchored = true;
        }
      for (int y = 18; y <= 80; ++y)
        for (int x : {left, right}) {
          check.setParticle(x, y, wall);
          check.getParticleRef(x, y).anchored = true;
        }
      const int heavy = db.getMaterial(others[sample]).density > db.getMaterial(water).density
                            ? others[sample]
                            : water;
      const int light = heavy == water ? others[sample] : water;
      for (int y = 19; y < 80; ++y)
        for (int x = left + 1; x < right; ++x)
          check.setParticle(x, y, y < 49 ? heavy : light);
    }
    auto total = [&](int id) {
      double value = 0;
      for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 128; ++x)
          value += mixture.componentVolume(check.getParticle(x, y), id);
      return value;
    };
    const std::array<double, 4> before = {total(water), total(others[0]), total(others[1]),
                                          total(others[2])};
    auto capture = [&](const char *path) {
      check.setScale(7, 7);
      check.setPosition(170, 35);
      check.setGraphicsQuality(2);
      window.clear(sf::Color(12, 15, 19));
      check.render(window);
      sf::Texture picture;
      if (!picture.create(window.getSize().x, window.getSize().y))
        return false;
      picture.update(window);
      return picture.copyToImage().saveToFile(path);
    };
    bool passed = capture("multiphase-before.png");
    for (int step = 0; step < 90; ++step)
      check.update(World::fixedTimeStep());
    for (int sample = 0; sample < 3; ++sample) {
      const int heavy = db.getMaterial(others[sample]).density > db.getMaterial(water).density
                            ? others[sample]
                            : water;
      double lower = 0;
      for (int y = 49; y < 80; ++y)
        for (int x = 13 + sample * 36; x < 38 + sample * 36; ++x)
          lower += mixture.componentVolume(check.getParticle(x, y), heavy);
      passed = passed && lower > 10 && std::abs(total(others[sample]) - before[sample + 1]) < .02;
      std::cout << "Multiphase " << db.getMaterial(others[sample]).name << " lower_heavy=" << lower
                << " volume_error=" << total(others[sample]) - before[sample + 1] << '\n';
    }
    passed = passed && std::abs(total(water) - before[0]) < .03 &&
             check.getRigidBodies().stats().rejectedSteps == 0 && capture("multiphase-after.png");
    std::cout << "Multiphase native passed=" << passed
              << " water_error=" << total(water) - before[0] << '\n';
    World impact(128, 128);
    impact.createPhysicsExperiment(4, 719);
    impact.setGravityScale(.7f);
    const int oil = db.getId("Oil"), surface = 84;
    for (int y = surface; y < surface + 6; ++y)
      for (int x = 0; x < 128; ++x)
        if (impact.getParticle(x, y).matId == water)
          impact.setParticle(x, y, oil);
    auto impactBudget = [&] {
      std::array<double, 3> result{};
      for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x) {
          const auto p = impact.getParticle(x, y);
          result[0] += mixture.componentVolume(p, water);
          result[1] += mixture.componentVolume(p, oil);
          if (mixture.mixed(p))
            result[2] += p.volume;
          if (p.matId == db.getId("Steam"))
            result[0] += p.volume;
        }
      const auto state = impact.captureSnapshot();
      for (float volume : state.atmosphericVapor)
        result[0] += volume;
      for (float volume : state.atmosphericCloud)
        result[0] += volume;
      return result;
    };
    const auto impactBefore = impactBudget();
    physicalAudio.setEnabled(true);
    physicalAudio.setVolume(5);
    physicalAudio.setListener(64, 84, 64);
    physicalAudio.update(impact, 1.f / 60, false);
    for (int step = 0; step < 120; ++step) {
      impact.update(World::fixedTimeStep());
      physicalAudio.update(impact, 1.f / 60, false);
      passed = passed && physicalAudio.stats().activeVoices <= 8;
    }
    const auto impactAfter = impactBudget();
    passed = passed && std::abs(impactAfter[0] - impactBefore[0]) < .02 &&
             std::abs(impactAfter[1] - impactBefore[1]) < .02 && impactAfter[2] > 1;
    passed = passed && (!physicalAudio.stats().ready || physicalAudio.stats().submitted > 0);
    std::cout << "Mixed impact water_error=" << impactAfter[0] - impactBefore[0]
              << " oil_error=" << impactAfter[1] - impactBefore[1] << " mixed=" << impactAfter[2]
              << " physical_audio=" << physicalAudio.stats().submitted
              << " ready=" << physicalAudio.stats().ready << '\n';
    physicalAudio.setEnabled(false);
    physicalAudio.update(impact, 1.f / 60, false);
    passed = passed && physicalAudio.stats().activeVoices == 0;
    impact.setScale(5, 5);
    impact.setPosition(290, 30);
    impact.setGraphicsQuality(2);
    window.clear(sf::Color(12, 15, 19));
    impact.render(window);
    sf::Texture picture;
    if (!picture.create(window.getSize().x, window.getSize().y))
      passed = false;
    else {
      picture.update(window);
      passed = passed && picture.copyToImage().saveToFile("multiphase-impact-after.png");
    }
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--gpu-physics-check") {
    std::string report;
    const bool pressurePassed = checkGpuPressure(report);
    std::cout << report;
    bool worldPassed = false;
    if (pressurePassed) {
      worldPassed = checkGpuWorldPhysics(window, report);
      std::cout << report;
    }
    ImGui::SFML::Shutdown();
    return pressurePassed && worldPassed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--laboratory-physics-check") {
    auto capture = [&](World &check, const std::string &path) {
      check.setGraphicsQuality(2);
      check.setScale(4, 4);
      check.setPosition(240, 100);
      window.clear(sf::Color(12, 15, 19));
      check.render(window);
      sf::Texture result;
      if (!result.create(window.getSize().x, window.getSize().y))
        throw std::runtime_error("Capture allocation failed");
      result.update(window);
      if (!result.copyToImage().saveToFile(path))
        throw std::runtime_error("Capture save failed");
    };
    auto materialVolume = [&](const World &check, int material) {
      double volume = 0;
      for (int y = 0; y < check.getHeight(); ++y)
        for (int x = 0; x < check.getWidth(); ++x) {
          const auto p = check.getParticle(x, y);
          if (p.matId == material)
            volume += p.volume;
        }
      return volume;
    };
    auto pieces = [&](const World &check, int material) {
      int count = 0;
      for (const auto &body : check.getRigidBodies().exportState())
        if (!body.anchored && !body.cells.empty() && body.cells[0].particle.matId == material)
          ++count;
      return count;
    };
    const int wood = db.getId("Wood"), metal = db.getId("Metal"), glass = db.getId("Glass"),
              wall = db.getId("Wall");
    bool passed = true;
    double angles[2]{};
    for (int sample = 0; sample < 2; ++sample) {
      World check(192, 128);
      check.createLaboratory();
      check.wind = sample ? 16.f : 0.f;
      for (int y = 96; y < 120; ++y)
        for (int x = 60; x < 64; ++x)
          check.setParticle(x, y, wood);
      if (sample)
        capture(check, "laboratory-wind-before.png");
      for (int step = 0; step < 40; ++step) {
        check.update(World::fixedTimeStep());
        for (const auto &body : check.getRigidBodies().exportState())
          if (!body.anchored)
            angles[sample] = std::max(angles[sample], std::abs(static_cast<double>(body.angle)));
      }
      if (sample)
        capture(check, "laboratory-wind-after.png");
      passed = passed && materialVolume(check, wood) == 96 &&
               check.getRigidBodies().stats().rejectedSteps == 0;
    }
    passed = passed && angles[0] < .05 && angles[1] > .3;
    std::cout << "Laboratory wind passed=" << passed << '\n';
    int counts[3]{};
    for (int sample = 0; sample < 3; ++sample) {
      World check(192, 128);
      check.createLaboratory();
      check.setGravityScale(0);
      for (int y = 10; y < 120; ++y) {
        check.setParticle(95, y, wall);
        check.getParticleRef(95, y).anchored = true;
      }
      const int material = sample == 1 ? metal : glass;
      const int created = check.launchObject(sample == 2 ? 85 : 35, 55, material, 4, 1, 0,
                                             sample == 2 ? 1.f : 20.f);
      for (int step = 0; step < (sample == 2 ? 180 : 60); ++step)
        check.update(World::fixedTimeStep());
      counts[sample] = pieces(check, material);
      if (sample == 2)
        for (const auto &body : check.getRigidBodies().exportState())
          if (!body.anchored) {
            std::cout << "Slow impact x=" << body.x << " velocity=" << body.vx * Units::CellMeters
                      << '\n';
            const float reboundBound = 95 - 4.5f - .1f * 3.f / Units::CellMeters;
            passed = passed && body.x > reboundBound && std::abs(body.vx * Units::CellMeters) < .1;
          }
      passed = passed && created > 0 && materialVolume(check, material) == created &&
               check.getRigidBodies().stats().rejectedSteps == 0;
      if (sample == 0)
        capture(check, "laboratory-glass-impact.png");
    }
    passed = passed && counts[0] > counts[1] && counts[1] == 1 && counts[2] == 1;
    std::cout << "Laboratory impact passed=" << passed << '\n';
    World dragged(192, 128);
    dragged.createLaboratory();
    dragged.setGravityScale(0);
    for (int y = 10; y < 120; ++y) {
      dragged.setParticle(80, y, wall);
      dragged.getParticleRef(80, y).anchored = true;
    }
    for (int y = 50; y < 56; ++y)
      for (int x = 40; x < 46; ++x)
        dragged.setParticle(x, y, metal);
    const bool grabbed = dragged.beginDrag(42, 52, 20);
    passed = passed && grabbed;
    dragged.dragTo(110, 45, 20);
    for (int step = 0; step < 90; ++step)
      dragged.update(World::fixedTimeStep());
    for (int y = 0; y < 128; ++y)
      for (int x = 80; x < 192; ++x)
        passed = passed && dragged.getParticle(x, y).matId != metal;
    dragged.endDrag();
    passed = passed && !dragged.isDragging() && materialVolume(dragged, metal) == 36;
    std::cout << "Laboratory drag passed=" << passed << '\n';
    capture(dragged, "laboratory-drag-wall.png");
    double velocities[2]{};
    for (int sample = 0; sample < 2; ++sample) {
      World check(192, 128);
      check.createLaboratory();
      check.setGravityScale(0);
      if (sample)
        for (int y = 20; y < 110; ++y)
          for (int x = 10; x < 180; ++x)
            check.setParticle(x, y, db.getId("Water"));
      for (int y = 50; y < 56; ++y)
        for (int x = 45; x < 51; ++x) {
          check.setParticle(x, y, metal);
          check.getParticleRef(x, y).velocityX = 2.f / (Units::CellMeters * Units::SimulationHz);
        }
      for (int step = 0; step < 30; ++step)
        check.update(World::fixedTimeStep());
      for (const auto &body : check.getRigidBodies().exportState())
        if (!body.anchored)
          velocities[sample] = body.vx * Units::CellMeters;
      passed = passed && materialVolume(check, metal) == 36 && std::isfinite(velocities[sample]);
      if (sample)
        capture(check, "laboratory-underwater.png");
    }
    passed = passed && velocities[1] < velocities[0] * .95;
    std::cout << "Laboratory physics wind_angles=" << angles[0] << ',' << angles[1]
              << " pieces_glass_metal_slow=" << counts[0] << ',' << counts[1] << ',' << counts[2]
              << " dry_wet_velocity=" << velocities[0] << ',' << velocities[1]
              << " passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--fluid-ghost-check") {
    bool passed = true;
    const AqueousMixture aqueous(db);
    const LiquidMixture mixture(db);
    for (const char *name : {"Resin", "Mud", "Oil", "Fuel", "Alkali", "Acid"}) {
      World check(128, 96);
      check.createLaboratory(719);
      check.setGravityScale(0);
      check.setGraphicsQuality(2);
      check.setScale(8, 8);
      check.setPosition(80, -350);
      const int water = db.getId("Water"), other = db.getId(name), wall = db.getId("Wall");
      for (int x = 20; x <= 110; ++x)
        for (int y : {64, 66}) {
          check.setParticle(x, y, wall);
          check.getParticleRef(x, y).anchored = true;
        }
      for (int x : {20, 110}) {
        check.setParticle(x, 65, wall);
        check.getParticleRef(x, 65).anchored = true;
      }
      for (int x = 26; x < 38; ++x) {
        check.setParticle(x, 65, water);
        check.getParticleRef(x, 65).velocityX = .35f;
      }
      check.setParticle(38, 65, other);
      check.getParticleRef(38, 65).volume = .004f;
      auto capture = [&](const char *when) {
        window.clear(sf::Color(12, 15, 19));
        check.render(window);
        sf::Texture picture;
        if (!picture.create(window.getSize().x, window.getSize().y))
          throw std::runtime_error("Fluid capture allocation failed");
        picture.update(window);
        if (!picture.copyToImage().saveToFile(std::string("fluid-ghost-") + name + "-" + when +
                                              ".png"))
          throw std::runtime_error("Fluid capture save failed");
      };
      auto amounts = [&]() {
        std::array<double, 3> result{};
        for (int y = 0; y < 96; ++y)
          for (int x = 0; x < 128; ++x) {
            const auto p = check.getParticle(x, y);
            for (const auto &component : mixture.components(p)) {
              if (aqueous.contains(component.material)) {
                result[0] += component.volume;
                if (x > 38)
                  result[2] += component.volume;
              }
              if (component.material == other)
                result[1] += component.volume;
            }
          }
        return result;
      };
      const auto before = amounts();
      if (other == db.getId("Resin") || other == db.getId("Mud"))
        capture("before");
      for (int step = 0; step < 45; ++step)
        check.update(World::fixedTimeStep());
      const auto after = amounts();
      bool sealed = true;
      for (int x = 20; x <= 110; ++x)
        for (int y : {64, 66})
          sealed = sealed && check.getParticle(x, y).matId == wall;
      const bool reactive = other == db.getId("Acid");
      const bool traceValid = reactive ? after[1] <= before[1] && check.getStats().reactions > 0
                                       : std::abs(after[1] - before[1]) < 1e-6;
      const bool valid =
          after[2] > 4 && std::abs(after[0] - before[0]) < .006 && traceValid && sealed;
      passed = passed && valid;
      std::cout << "Fluid ghost " << name << " downstream=" << after[2] << " volume=" << after[0]
                << " trace=" << after[1] << " sealed=" << sealed << " passed=" << valid << '\n';
      if (other == db.getId("Resin") || other == db.getId("Mud"))
        capture("after");
    }
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--aqueous-check") {
    const AqueousMixture aqueous(db);
    auto totals = [&](const World &check) {
      std::array<double, 4> result{};
      for (int y = 0; y < check.getHeight(); ++y)
        for (int x = 0; x < check.getWidth(); ++x) {
          const auto p = check.getParticle(x, y);
          if (p.matId == db.getId("Steam"))
            result[3] += p.volume;
          if (!aqueous.contains(p.matId))
            continue;
          const double v = p.volume, f = aqueous.fraction(p);
          result[0] += v;
          result[1] += v * f;
          if (f > 1e-6 && f < 1 - 1e-6)
            result[2] += v;
        }
      result[3] += result[0];
      const auto state = check.captureSnapshot();
      for (float v : state.atmosphericVapor)
        result[3] += v;
      for (float v : state.atmosphericCloud)
        result[3] += v;
      return result;
    };
    auto capture = [&](World &check, const std::string &path) {
      window.clear(sf::Color(12, 15, 19));
      check.render(window);
      sf::Texture result;
      if (!result.create(window.getSize().x, window.getSize().y))
        throw std::runtime_error("Capture allocation failed");
      result.update(window);
      if (!result.copyToImage().saveToFile(path))
        throw std::runtime_error("Capture save failed");
    };
    World channel(128, 96);
    channel.createLaboratory(719);
    channel.setGravityScale(0);
    channel.automaticWeather = false;
    channel.dayNightEnabled = false;
    channel.wind = 0;
    channel.daylight = .85f;
    channel.setGraphicsQuality(2);
    channel.setScale(6, 6);
    channel.setPosition(200, 40);
    for (int x = 20; x < 111; ++x)
      for (int y : {64, 66}) {
        channel.setParticle(x, y, db.getId("Wall"));
        channel.getParticleRef(x, y).anchored = true;
      }
    for (int x : {20, 110}) {
      channel.setParticle(x, 65, db.getId("Wall"));
      channel.getParticleRef(x, 65).anchored = true;
    }
    for (int x = 26; x < 38; ++x) {
      channel.setParticle(x, 65, aqueous.water);
      channel.getParticleRef(x, 65).velocityX = .35f;
    }
    channel.setParticle(38, 65, aqueous.brine);
    channel.getParticleRef(38, 65).volume = .004f;
    const auto initial = totals(channel);
    capture(channel, "aqueous-channel-before.png");
    for (int step = 0; step < 45; ++step)
      channel.update(World::fixedTimeStep());
    const auto final = totals(channel);
    capture(channel, "aqueous-channel-after.png");
    double downstream = 0;
    for (int x = 39; x < 110; ++x) {
      const auto p = channel.getParticle(x, 65);
      if (aqueous.contains(p.matId))
        downstream += p.volume;
    }
    bool passed = downstream > 4 && std::abs(initial[0] - final[0]) < .002 &&
                  std::abs(initial[1] - final[1]) < .00001;
    std::cout << "Aqueous channel downstream=" << downstream << " volume=" << final[0]
              << " brine=" << final[1] << '\n';
    World tank(256, 192);
    tank.createPhysicsExperiment(6, 719);
    tank.automaticWeather = false;
    tank.dayNightEnabled = false;
    tank.wind = 0;
    tank.daylight = .85f;
    tank.setGraphicsQuality(2);
    tank.setScale(3, 3);
    tank.setPosition(240, 80);
    const auto tankInitial = totals(tank);
    capture(tank, "aqueous-impact-before.png");
    for (int step = 0; step < 180; ++step)
      tank.update(World::fixedTimeStep());
    const auto tankFinal = totals(tank);
    capture(tank, "aqueous-impact-after.png");
    passed = passed && tankFinal[2] > 1 && std::abs(tankInitial[3] - tankFinal[3]) < .02 &&
             std::abs(tankInitial[1] - tankFinal[1]) < .02 &&
             tank.getRigidBodies().stats().rejectedSteps == 0;
    std::cout << "Aqueous impact mixed=" << tankFinal[2]
              << " volume_error=" << tankFinal[0] - tankInitial[0]
              << " water_budget_error=" << tankFinal[3] - tankInitial[3]
              << " brine_error=" << tankFinal[1] - tankInitial[1] << " passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--liquid-coverage-check") {
    World check(64, 64);
    check.createLaboratory(719);
    check.setGraphicsQuality(2);
    check.daylight = .85f;
    check.setScale(8, 8);
    check.setPosition(200, 80);
    auto capture = [&](const std::string &path) {
      window.clear(sf::Color(12, 15, 19));
      check.render(window);
      sf::Texture result;
      if (!result.create(window.getSize().x, window.getSize().y))
        throw std::runtime_error("Capture allocation failed");
      result.update(window);
      auto pixels = result.copyToImage();
      if (!path.empty() && !pixels.saveToFile(path))
        throw std::runtime_error("Capture save failed");
      return pixels.getPixel(396, 276);
    };
    const auto background = capture("");
    bool passed = true;
    for (const char *name : {"Water", "Saltwater", "Oil", "Resin", "Mud", "Fuel", "Alkali", "Lava",
                             "Acid", "MoltenMetal", "MoltenGlass"}) {
      const int water = db.getId(name);
      int fullDifference = 0;
      sf::Color previous;
      for (float volume : {.004f, .02f, .125f, .49f, .5f, .51f, 1.f}) {
        check.setParticle(24, 24, water);
        check.getParticleRef(24, 24).volume = volume;
        const auto color = capture(water != db.getId("Water") ? ""
                                   : volume == .004f          ? "liquid-coverage-thin.png"
                                   : volume == 1              ? "liquid-coverage-full.png"
                                                              : "");
        const int difference =
            std::max({std::abs(int(color.r) - background.r), std::abs(int(color.g) - background.g),
                      std::abs(int(color.b) - background.b)});
        passed =
            passed && check.getParticle(24, 24).volume == volume && check.getSimulationSteps() == 0;
        if (volume == .004f)
          passed = passed && difference <= 3;
        if (volume == .5f || volume == .51f)
          passed = passed && std::max({std::abs(int(color.r) - previous.r),
                                       std::abs(int(color.g) - previous.g),
                                       std::abs(int(color.b) - previous.b)}) <= 5;
        if (volume == 1)
          fullDifference = difference;
        previous = color;
        std::cout << "liquid " << name << " coverage=" << volume
                  << " pixel_difference=" << difference << '\n';
      }
      passed = passed && fullDifference > (water == db.getId("Water") ? 20 : 3) &&
               check.getEffectsStats().active;
    }
    std::cout << "Liquid shader coverage passed=" << passed << '\n';
    ImGui::SFML::Shutdown();
    return passed ? 0 : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--shader-check") {
    World check(256, 192);
    check.createPhysicsExperiment(3, 719);
    check.setScale(3, 3);
    check.setPosition(240, 80);
    for (int step = 0; step < 30; ++step)
      check.update(World::fixedTimeStep());
    const auto state = check.captureSnapshot();
    auto capture = [&](const std::string &path) {
      window.clear(sf::Color(12, 15, 19));
      check.render(window);
      sf::Texture result;
      if (!result.create(window.getSize().x, window.getSize().y))
        throw std::runtime_error("Capture allocation failed");
      result.update(window);
      auto pixels = result.copyToImage();
      if (!path.empty() && !pixels.saveToFile(path))
        throw std::runtime_error("Capture save failed");
      return pixels;
    };
    check.setGraphicsQuality(0);
    const auto low = capture("shader-check-cpu.png");
    const bool fallback = !check.getEffectsStats().active;
    check.setGraphicsQuality(2);
    const auto high = capture("shader-check-high.png");
    const auto effects = check.getEffectsStats();
    const auto same = capture("");
    const auto bytes = static_cast<std::size_t>(high.getSize().x) * high.getSize().y * 4;
    const bool cache =
        check.getRenderTimings().reusedTexture &&
        std::equal(high.getPixelsPtr(), high.getPixelsPtr() + bytes, same.getPixelsPtr());
    const bool different =
        !std::equal(low.getPixelsPtr(), low.getPixelsPtr() + bytes, high.getPixelsPtr());
    const auto after = check.captureSnapshot();
    bool unchanged = state.temperature == after.temperature && state.humidity == after.humidity &&
                     state.nutrients == after.nutrients && state.soilWater == after.soilWater &&
                     state.simulationSteps == after.simulationSteps &&
                     state.elapsedTime == after.elapsedTime && state.reactions == after.reactions &&
                     state.grid.size() == after.grid.size();
    for (std::size_t i = 0; i < state.grid.size() && unchanged; ++i) {
      const auto &a = state.grid[i], &b = after.grid[i];
      unchanged = a.matId == b.matId && a.volume == b.volume && a.velocityX == b.velocityX &&
                  a.velocityY == b.velocityY && a.subcellX == b.subcellX &&
                  a.subcellY == b.subcellY && a.damage == b.damage && a.anchored == b.anchored &&
                  a.age == b.age;
    }
    check.daylight = .85f;
    capture("shader-check-day.png");
    window.setSize({1280, 720});
    window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
    capture("shader-check-1280x720.png");
    window.setSize({1920, 1080});
    window.setView(sf::View(sf::FloatRect(0, 0, 1920, 1080)));
    check.setScale(4, 4);
    check.setPosition(430, 140);
    capture("shader-check-1920.png");
    check.renderMode = World::RenderMode::Temperature;
    capture("shader-check-temperature.png");
    std::cout << "Shaders supported=" << effects.supported << " active=" << effects.active
              << " fallback=" << fallback << " changed_pixels=" << different << " cache=" << cache
              << " physics_unchanged=" << unchanged << " upload_bytes=" << effects.uploadBytes
              << '\n';
    ImGui::SFML::Shutdown();
    return effects.supported && effects.active && fallback && different && cache && unchanged ? 0
                                                                                              : 5;
  }
  if (argc == 2 && std::string(argv[1]) == "--render-cache-check") {
#ifndef MATTERBLOOM_LEGACY_PROFILE
    World check(64, 64);
    check.createLaboratory(719);
    check.setGraphicsQuality(2);
    check.setScale(8, 8);
    check.setPosition(200, 100);
    check.setParticle(20, 20, db.getId("Lava"));
    auto capture = [&]() {
      window.clear(sf::Color(12, 15, 19));
      check.render(window);
      sf::Texture result;
      result.create(window.getSize().x, window.getSize().y);
      result.update(window);
      return result.copyToImage();
    };
    const auto before = capture();
    const bool firstMiss = !check.getRenderTimings().reusedTexture;
    const auto same = capture();
    const bool hit = check.getRenderTimings().reusedTexture;
    const auto bytes = static_cast<std::size_t>(before.getSize().x) * before.getSize().y * 4;
    const bool identical =
        std::equal(before.getPixelsPtr(), before.getPixelsPtr() + bytes, same.getPixelsPtr());
    check.changeTemperature(20, 20, -.3f);
    const auto heated = capture();
    const bool changed =
        !check.getRenderTimings().reusedTexture &&
        !std::equal(before.getPixelsPtr(), before.getPixelsPtr() + bytes, heated.getPixelsPtr());
    check.renderMode = World::RenderMode::Temperature;
    capture();
    const bool modeMiss = !check.getRenderTimings().reusedTexture;
    capture();
    const bool modeHit = check.getRenderTimings().reusedTexture;
    check.resize(96, 64);
    capture();
    const bool resizeMiss = !check.getRenderTimings().reusedTexture;
    ImGui::SFML::Shutdown();
    if (firstMiss && hit && identical && changed && modeMiss && modeHit && resizeMiss) {
      std::cout << "Render cache: identical pixels, edits, temperature, view and resize passed\n";
      return 0;
    }
    return 5;
#else
    ImGui::SFML::Shutdown();
    return 2;
#endif
  }

  World world(INITIAL_WORLD_SIZE, INITIAL_WORLD_SIZE);
  const char *gpuPhysics = std::getenv("MATTERBLOOM_GPU_PHYSICS");
  if (!gpuPhysics || std::string(gpuPhysics) != "0")
    world.setPressureBackend(createGpuPressureBackend());
  int generationDimensions = 1;
  int initialExperiment = 0;
  world.createLaboratory(1);
  world.rainEnabled = false;
  world.automaticWeather = false;
  world.dayNightEnabled = false;
  Preferences preferences;
  preferences.load();
  audio.enabled = preferences.soundEnabled;
  audio.volume = preferences.soundVolume;
  world.setGraphicsQuality(preferences.graphicsQuality);
  world.setGravityScale(preferences.tuning.gravity);
  world.setRenderTuning(preferences.tuning.heatGlow, preferences.tuning.lightStrength);
  window.setVerticalSyncEnabled(preferences.tuning.verticalSync);
  window.setFramerateLimit(
      preferences.tuning.verticalSync ? 0u : static_cast<unsigned>(preferences.tuning.fpsLimit));
  History history;
  std::filesystem::path activeFile;
  std::string status = "Laboratorio pronto";
  int brush = db.getId("Sand");
  int radius = 4;
  int tool = 0;
  float thermalIntensity = 0.10f;
  float forceIntensity = preferences.toolStrength;
  float forceAngle = 35.0f;
  int view = 0;
  bool showSettings = false;
#ifndef _WIN32
  char pathInput[512] = "mundo.mbw";
#endif
  bool paused = false;
  GameScreen screen = GameScreen::Playing;
  char slotName[64] = "Meu-laboratorio";
  std::vector<std::filesystem::path> saveSlots;
  std::uint64_t nextStrokeStep = 0, nextAimStep = 0;
  bool forceApplied = false;
  bool stepOnce = false;
  bool showPanel = true;
  bool dragging = false;
  bool temporaryHand = false;
  int previousHandTool = 0;
  std::uint32_t inspectedHuman = 0;
  bool stroking = false;
  bool panning = false;
  bool picking = false;
  bool aiming = false;
  bool aimFiring = false;
  bool continuousFire = false;
  int buildShape = 0;
  bool buildFilled = false, buildGesture = false, selectionReady = false;
  bool buildWasPaused = false;
  Construction::Point buildStart{}, buildEnd{};
  Construction::Stamp clipboard, objectStamp;
  LaboratoryHud::HotbarState sandboxSettings = preferences.sandbox;
  SandboxEffects sandboxEffects;
  std::array<int, 4> objectStampKey{{-1, -1, -1, -1}};
  bool weaponEquipped = false, weaponFiring = false;
  sf::Vector2f weaponGripWorld, weaponGripLocal, muzzleLocal;
  std::uint64_t weaponBodyId = 0;
  float weaponAngle = 0;
  int weaponActiveKind = -1;
  bool connectionPending = false;
  sf::Vector2f connectionStart;
  std::vector<Construction::Point> buildPreview;
  std::vector<sf::Vertex> previewVertices;
  std::array<int, 8> previewKey{};
  previewKey.fill(-10000);
  LaboratoryHud::PaletteState paletteState;
  bool placeEmitterMode = false;
  sf::Vector2i aimAnchorScreen(0, 0), aimCursorScreen(0, 0), aimAnchorWorld(0, 0);
  float zoom = 1.0f;
  sf::Vector2f pan(0, 0);
  sf::Vector2i previous(-1, -1);
  sf::Vector2i panPrevious(-1, -1);
  SimulationPacer pacer;
  float statsTimer = 0.0f;
  float fps = 60.0f;
  float simulationMs = 0.0f;
  float graphicsMs = 0.0f;
  float effectiveTicksPerSecond = 0.0f;
  WorldStats stats = world.getStats();
  sf::Clock clock;

  auto hudState = [&] {
    LaboratoryHud::HotbarState state;
    state.tool = tool;
    state.radius = radius;
    state.shape = buildShape;
    state.force = forceIntensity;
    state.angle = forceAngle;
    state.thermal = thermalIntensity;
    state.scale = preferences.uiScale;
    state.continuous = continuousFire;
    state.filled = buildFilled;
    state.canPaste = !clipboard.empty();
    state.hasSelection = selectionReady;
    state.materialName = materialLabel(brush);
    state.volts = sandboxSettings.volts;
    state.polarity = sandboxSettings.polarity;
    state.connectionType = sandboxSettings.connectionType;
    state.connectionStrengthKN = sandboxSettings.connectionStrengthKN;
    state.weaponKind = sandboxSettings.weaponKind;
    state.weaponAmmo = world.getProjectileSystem().ammo(
        static_cast<ProjectileSystem::Weapon>(std::clamp(state.weaponKind, 0, 2)));
    state.objectKind = sandboxSettings.objectKind;
    state.objectWidth = sandboxSettings.objectWidth;
    state.objectHeight = sandboxSettings.objectHeight;
    state.temperatureUnit = static_cast<Units::Temperature>(preferences.temperatureUnit);
    return state;
  };
  auto sideBounds = [&](bool right) {
    const auto size = window.getSize();
    const float ui = preferences.uiScale;
    const auto bar = LaboratoryHud::hotbarBounds(ImVec2(float(size.x), float(size.y)), hudState());
    const float y = 18 + 64 * ui, w = (right ? 260 : 238) * ui, x = right ? size.x - w - 12 : 12;
    const float h = std::max(140.f, std::min((right ? 485.f : 450.f) * ui, bar.min.y - y - 12));
    return LaboratoryHud::Rect{{x, y}, {x + w, y + h}};
  };
  auto blocksCanvas = [&](sf::Vector2i pointer) {
    if (showSettings || screen != GameScreen::Playing)
      return true;
    if (!showPanel)
      return false;
    const auto size = window.getSize();
    if (pointer.x >= 10 && pointer.x < float(size.x) - 10 && pointer.y >= 8 &&
        pointer.y < 8 + 64 * preferences.uiScale)
      return true;
    if (preferences.showMaterials && sideBounds(false).contains(float(pointer.x), float(pointer.y)))
      return true;
    if (preferences.showEnvironment &&
        sideBounds(true).contains(float(pointer.x), float(pointer.y)))
      return true;
    return LaboratoryHud::hotbarBounds(ImVec2(float(size.x), float(size.y)), hudState())
        .contains(float(pointer.x), float(pointer.y));
  };
  auto refreshObjectStamp = [&] {
    const std::array<int, 4> key{{brush, sandboxSettings.objectKind, sandboxSettings.objectWidth,
                                  sandboxSettings.objectHeight}};
    if (key != objectStampKey) {
      const auto kind = static_cast<SandboxObjects::Kind>(key[1]);
      objectStamp =
          kind == SandboxObjects::Kind::Human
              ? Anatomy::previewStamp()
              : SandboxObjects::makeStamp(
                    kind, key[1] < 6 && RigidBodySystem::isCohesiveMaterial(key[0]) ? key[0] : 0);
      objectStampKey = key;
    }
  };
  auto copySelection = [&] {
    if (!selectionReady)
      return;
    clipboard = Construction::copyRegion(world, buildStart, buildEnd);
    if (!clipboard.empty()) {
      tool = 19;
      status = "Copia pronta | R gira 90 graus | clique posiciona | Esc cancela";
    } else
      status = "A selecao nao contem materia";
  };
  auto frameExperiment = [&] {
    int minX = world.getWidth(), minY = world.getHeight(), maxX = -1, maxY = -1;
    for (int y = 0; y < world.getHeight(); ++y)
      for (int x = 0; x < world.getWidth(); ++x) {
        const auto particle = world.getParticle(x, y);
        if (!particle.matId || particle.volume <= 0)
          continue;
        if (particle.anchored && particle.matId == db.getId("Wall") &&
            (x < 5 || x >= world.getWidth() - 5 || y >= world.getHeight() - 8))
          continue;
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        maxX = std::max(maxX, x);
        maxY = std::max(maxY, y);
      }
    const auto size = window.getSize();
    fillCanvas = false;
    zoom = 1;
    pan = {0, 0};
    if (maxX < 0)
      return;
    const auto left = sideBounds(false), right = sideBounds(true);
    const auto bar = LaboratoryHud::hotbarBounds(ImVec2(float(size.x), float(size.y)), hudState());
    const float x0 = showPanel && preferences.showMaterials ? left.max.x + 14 : 20;
    const float x1 =
        showPanel && preferences.showEnvironment ? right.min.x - 14 : float(size.x) - 20;
    const float y0 = showPanel ? 82 * preferences.uiScale : 20,
                y1 = showPanel ? bar.min.y - 14 : float(size.y) - 20;
    const float wanted = std::min(std::max(80.f, x1 - x0) / (maxX - minX + 8),
                                  std::max(80.f, y1 - y0) / (maxY - minY + 8));
    zoom = std::clamp(wanted / scaleFor(size, 0, 1, world), .1f, 12.f);
    const auto base = originFor(size, 0, zoom, pan, world);
    const float scale = scaleFor(size, 0, zoom, world);
    pan = {(x0 + x1) * .5f - (minX + maxX + 1) * .5f * scale - base.x,
           (y0 + y1) * .5f - (minY + maxY + 1) * .5f * scale - base.y};
  };
  auto undo = [&] {
    world.endDrag();
    dragging = false;
    if (history.goBack(world)) {
      paused = true;
      pacer.reset();
      status = "Ação desfeita. Simulação pausada";
    }
  };
  auto redo = [&] {
    world.endDrag();
    dragging = false;
    if (history.goForward(world)) {
      paused = true;
      pacer.reset();
      status = "Ação refeita. Simulação pausada";
    }
  };
  auto refreshSaves = [&] {
    saveSlots.clear();
    std::error_code error;
    if (!std::filesystem::exists("saves", error))
      return;
    for (const auto &entry : std::filesystem::directory_iterator("saves", error)) {
      if (error || saveSlots.size() >= 64)
        break;
      if (entry.is_regular_file(error) && entry.path().extension() == ".mbw")
        saveSlots.push_back(entry.path());
    }
    std::sort(saveSlots.begin(), saveSlots.end());
  };
  refreshSaves();
  auto saveFile = [&](bool forceDialog) {
#ifdef _WIN32
    const auto target =
        forceDialog || activeFile.empty() ? chooseFile(window, true) : std::optional(activeFile);
#else
    const std::optional<std::filesystem::path> target =
        forceDialog || activeFile.empty() ? std::filesystem::path(pathInput) : activeFile;
#endif
    if (target) {
      if (world.save(*target)) {
        activeFile = *target;
        status = "Mundo salvo: " + activeFile.filename().u8string();
      } else {
        status = "Não foi possível salvar o mundo";
      }
    }
  };
  auto acceptLoadedWorld = [&](const std::filesystem::path &path) {
    world.endDrag();
    dragging = false;
    history = History{};
    activeFile = path;
    paused = true;
    screen = GameScreen::Playing;
    pacer.reset();
    status = "Mundo carregado: " + activeFile.filename().u8string();
  };
  auto openFile = [&] {
#ifdef _WIN32
    const auto target = chooseFile(window, false);
#else
    const std::optional<std::filesystem::path> target = std::filesystem::path(pathInput);
#endif
    if (!target)
      return;
    if (world.load(*target)) {
      acceptLoadedWorld(*target);
    } else {
      status = "Arquivo inválido ou incompatível";
    }
  };
  auto saveSlot = [&] {
    std::string safe;
    for (const unsigned char character : std::string(slotName)) {
      if (std::isalnum(character) || character == '-' || character == '_')
        safe += static_cast<char>(character);
      else if (character == ' ')
        safe += '_';
    }
    if (safe.empty())
      safe = "laboratorio";
    std::error_code error;
    std::filesystem::create_directories("saves", error);
    if (error) {
      status = "Nao foi possivel criar a pasta saves";
      return;
    }
    const auto path = std::filesystem::path("saves") / (safe + ".mbw");
    if (std::filesystem::exists(path, error)) {
      const auto backup = std::filesystem::path("saves") / (safe + ".mbw.bak");
      std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing,
                                 error);
      if (error) {
        status = "Nao foi possivel fazer backup do save anterior";
        return;
      }
    }
    if (world.save(path)) {
      activeFile = path;
      status = "Salvo em " + path.u8string();
      refreshSaves();
    } else {
      status = "Erro ao salvar mundo";
    }
  };
  auto loadSlot = [&](const std::filesystem::path &path) {
    if (world.load(path))
      acceptLoadedWorld(path);
    else
      status = "Nao foi possivel abrir " + path.filename().u8string();
  };

  auto generateWorld = [&] {
    world.endDrag();
    dragging = false;
    history.checkpoint(world);
    const std::array<sf::Vector2i, 6> sizes = {sf::Vector2i(128, 128), sf::Vector2i(256, 256),
                                               sf::Vector2i(512, 512), sf::Vector2i(512, 768),
                                               sf::Vector2i(768, 768), sf::Vector2i(1024, 768)};
    const auto target = sizes[static_cast<std::size_t>(generationDimensions)];
    if (world.getWidth() != target.x || world.getHeight() != target.y)
      world.resize(target.x, target.y);
    if (initialExperiment)
      world.createPhysicsExperiment(initialExperiment - 1, 1);
    else
      world.createLaboratory(1);
    world.rainEnabled = false;
    world.automaticWeather = false;
    world.dayNightEnabled = false;
    activeFile.clear();
    paused = false;
    screen = GameScreen::Playing;
    pacer.reset();
    zoom = 1;
    pan = {0, 0};
    view = 0;
    world.renderMode = World::RenderMode::Normal;
    status = "Laboratorio pronto";
    stats = world.getStats();
  };

  auto fireAim = [&] {
    if (!aiming || tool < FIRST_FORCE_TOOL || tool > 14)
      return;
    const float dx = static_cast<float>(aimAnchorScreen.x - aimCursorScreen.x);
    const float dy = static_cast<float>(aimAnchorScreen.y - aimCursorScreen.y);
    const float length = std::sqrt(dx * dx + dy * dy);
    const float angle = forceAngle * 3.1415926536f / 180.0f;
    const float ux = length >= 5.0f ? dx / length : std::cos(angle);
    const float uy = length >= 5.0f ? dy / length : -std::sin(angle);
    const float power = std::clamp(forceIntensity, 1.f, 100.f);
    if (placeEmitterMode) {
      World::Emitter device;
      device.x = aimAnchorWorld.x;
      device.y = aimAnchorWorld.y;
      device.materialId = brush;
      device.mode = static_cast<World::ForceMode>(tool - FIRST_FORCE_TOOL);
      device.intensity = power;
      device.radius = static_cast<float>(std::min(35, radius));
      device.directionX = ux;
      device.directionY = uy;
      status = world.installEmitter(device) ? "Emissor instalado"
                                            : "Limite de emissores ou posicao ocupada";
      if (status == "Emissor instalado")
        audio.play(0);
      return;
    }
    int x = aimAnchorWorld.x, y = aimAnchorWorld.y;
    const float r = std::min(96.0f, radius * 1.9f + 2.0f);
    if (tool == 9) {
      const int projectile = brush > 0 ? brush : db.getId("Stone");
      const int emitted = world.launchObject(x, y, projectile, radius, ux, uy, power);
      if (!emitted)
        world.applyForce(x, y, r, power, World::ForceMode::Launch, ux, uy);
      status = "Projetil lancado | " + std::to_string(emitted) + " celulas";
      audio.play(0);
    } else {
      const auto mode = static_cast<World::ForceMode>(tool - FIRST_FORCE_TOOL);
      const int affected = world.applyForce(x, y, r, power, mode, ux, uy, brush, true);
      status = "Ferramenta de mira: " + std::to_string(affected) + " celulas";
      if (affected > 0 && (tool == 12 || tool == 14))
        audio.play(tool == 14 ? 2 : 1);
    }
  };

  if (physicsScene >= 0) {
    if (physicsScene <= 2)
      world.createPhysicsExperiment(physicsScene, 719);
    else
      arrangeNativeBenchmark(world, physicsScene, 719);
    fillCanvas = false;
    zoom = 2.0f;
    if (physicsScene >= 8)
      pan.y = -(world.getHeight() * .5f - 44.f) * scaleFor(window.getSize(), 0, zoom, world);
    if (physicsCheck)
      showPanel = false;
    initialExperiment = physicsScene <= 2 ? physicsScene + 5 : physicsScene == 7 ? 8 : 0;
    preferences.tuning.speed = 1.0f;
    paused = physicsCheck;
    screen = GameScreen::Playing;
    stats = world.getStats();
    status = "Experimento fisico | 1x";
  }

  std::ofstream benchmarkCsv;
  int benchmarkFrame = 0;
  int benchmarkRows = 0;
  bool benchmarkFractured = false;
  if (physicsBenchmark) {
    world.resize(benchmarkWidth, benchmarkHeight);
    if (world.getWidth() != benchmarkWidth || world.getHeight() != benchmarkHeight ||
        world.getIndex(1, 1) != benchmarkWidth + 1) {
      ImGui::SFML::Shutdown();
      return 5;
    }
    arrangeNativeBenchmark(world, benchmarkScene, 61347);
    world.setGravityScale(0.70f);
    world.setGraphicsQuality(2);
    world.setRenderTuning(true, 1.0f);
#ifndef MATTERBLOOM_LEGACY_PROFILE
    world.setDetailedTimingEnabled(true);
#endif
    preferences.tuning.speed = 1.0f;
    preferences.tuning.physicsHz = 60;
    preferences.tuning.verticalSync = false;
    preferences.graphicsQuality = 2;
    window.setVerticalSyncEnabled(false);
    window.setFramerateLimit(benchmarkRealTime ? 120 : 0);
    fillCanvas = false;
    initialExperiment = benchmarkScene <= 2 ? benchmarkScene + 5 : 0;
    screen = GameScreen::Playing;
    paused = !benchmarkRealTime;
    audio.profileSubmissions = true;
    stats = world.getStats();
    benchmarkCsv.open(
        std::string(benchmarkRealTime ? "native-realtime-benchmark-" : "native-benchmark-") +
        std::to_string(benchmarkScene) + "-" + std::to_string(benchmarkWidth) + "x" +
        std::to_string(benchmarkHeight) + ".csv");
    if (!benchmarkCsv) {
      ImGui::SFML::Shutdown();
      return 4;
    }
    writeNativeProfileHeader(benchmarkCsv);
    clock.restart();
  }

  int uiCheckFrame = 0;
  bool uiCheckPassed = true;
  bool uiToolClick = false, uiMaterialClick = false, uiPaletteWheel = false;
  bool uiBuild = false, uiUndo = false, uiRedo = false, uiCopy = false, uiFavorites = false,
       uiFramed = false;
  bool uiObjectPlaced = false, uiObjectUndo = false, uiHuman = false, uiWeapon = false,
       uiShot = false;
  bool uiHeal = false, uiHand = false, uiHumanInspect = false, uiHumanLayout = true,
       uiMuzzle = false;
  bool uiStanding = false, uiLimbLoss = false;
  float uiStandingTorsoY = 0;
  std::size_t uiHandParticles = 0;
  std::size_t uiObjectBefore = 0;
  sf::Vector2i uiCheckPointer(640, 360);
  std::deque<sf::Event> injectedEvents;
  if (laboratoryUiCheck) {
    preferences.showMaterials = true;
    preferences.showEnvironment = true;
    preferences.uiScale = 1;
    world.resize(256, 192);
    world.createPhysicsExperiment(6, 1);
    world.setGraphicsQuality(2);
    window.setSize({1280, 720});
    window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
    window.setVerticalSyncEnabled(false);
    window.setFramerateLimit(60);
    screen = GameScreen::Playing;
    paused = true;
    fillCanvas = false;
    pan = {0, -160};
    tool = 9;
    forceIntensity = 20;
    radius = 4;
    sf::Mouse::setPosition({640, 360}, window);
  }
  while (window.isOpen()) {
    const auto benchmarkStart = physicsBenchmark ? ProfileClock::now() : ProfileClock::time_point{};
    if (physicsBenchmark)
      audio.submissionMs = 0;
    const sf::Time frame = clock.restart();
    const float dt = std::min(frame.asSeconds(), 0.10f);
    fps = fps * 0.94f + (frame.asSeconds() > 0 ? 1.0f / frame.asSeconds() : fps) * 0.06f;
    const float panel = 0.0f;
    sf::Event event;
    if (laboratoryUiCheck) {
      const auto testBar = LaboratoryHud::hotbarBounds(
          ImVec2(float(window.getSize().x), float(window.getSize().y)), hudState());
      const sf::Vector2i toolPoint(int(testBar.min.x + 116), int(testBar.min.y + 28));
      if (uiCheckFrame == 21) {
        screen = GameScreen::Playing;
        uiCheckPointer = toolPoint;
      }
      if (uiCheckFrame == 22 || uiCheckFrame == 25) {
        const sf::Vector2i point = uiCheckFrame == 22 ? toolPoint : sf::Vector2i(125, 300);
        uiCheckPointer = point;
        sf::Event click{};
        click.type = sf::Event::MouseButtonPressed;
        click.mouseButton.button = sf::Mouse::Left;
        click.mouseButton.x = point.x;
        click.mouseButton.y = point.y;
        injectedEvents.push_back(click);
      }
      if (uiCheckFrame == 24) {
        uiToolClick = tool == 17 && !stroking;
        uiCheckPointer = {125, 300};
      }
      if (uiCheckFrame == 27) {
        uiMaterialClick = brush == db.getId("Stone") && tool == 0 && !stroking;
      }
      if (uiCheckFrame == 28) {
        sf::Event wheel{};
        wheel.type = sf::Event::MouseWheelScrolled;
        wheel.mouseWheelScroll.wheel = sf::Mouse::VerticalWheel;
        wheel.mouseWheelScroll.delta = -2;
        wheel.mouseWheelScroll.x = 125;
        wheel.mouseWheelScroll.y = 300;
        injectedEvents.push_back(wheel);
      }
      if (uiCheckFrame == 29) {
        uiPaletteWheel = forceIntensity == 26;
        paletteState.category = 2;
        window.setSize({1280, 720});
        window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
        uiCheckPointer = {640, 300};
      }
      auto pointerFor = [&](int x, int y) {
        const auto origin = originFor(window.getSize(), 0, zoom, pan, world);
        const float scale = scaleFor(window.getSize(), 0, zoom, world);
        return sf::Vector2i(int(origin.x + (x + .5f) * scale), int(origin.y + (y + .5f) * scale));
      };
      auto mouseEvent = [&](sf::Event::EventType type, sf::Vector2i point) {
        uiCheckPointer = point;
        sf::Event mouse{};
        mouse.type = type;
        if (type == sf::Event::MouseMoved) {
          mouse.mouseMove.x = point.x;
          mouse.mouseMove.y = point.y;
        } else {
          mouse.mouseButton.button = sf::Mouse::Left;
          mouse.mouseButton.x = point.x;
          mouse.mouseButton.y = point.y;
        }
        injectedEvents.push_back(mouse);
      };
      auto keyEvent = [&](sf::Keyboard::Key key, bool control) {
        sf::Event press{};
        press.type = sf::Event::KeyPressed;
        press.key.code = key;
        press.key.control = control;
        injectedEvents.push_back(press);
      };
      if (uiCheckFrame == 33) {
        world.resize(128, 96);
        world.createLaboratory();
        zoom = 1;
        pan = {0, 0};
        paused = true;
        tool = 0;
        brush = db.getId("Stone");
        buildShape = 2;
        radius = 1;
        buildFilled = false;
        paletteState.category = 0;
        uiCheckPointer = pointerFor(40, 30);
      }
      if (uiCheckFrame == 34 || uiCheckFrame == 42)
        mouseEvent(sf::Event::MouseButtonPressed, pointerFor(40, 30));
      if (uiCheckFrame == 35 || uiCheckFrame == 43)
        mouseEvent(sf::Event::MouseMoved, pointerFor(52, 46));
      if (uiCheckFrame == 36 || uiCheckFrame == 44)
        mouseEvent(sf::Event::MouseButtonReleased, pointerFor(52, 46));
      if (uiCheckFrame == 37)
        uiBuild = world.getParticle(40, 30).matId == db.getId("Stone") &&
                  world.getParticle(46, 38).matId == 0;
      if (uiCheckFrame == 38)
        keyEvent(sf::Keyboard::Z, true);
      if (uiCheckFrame == 39)
        uiUndo = world.getParticle(40, 30).matId == 0;
      if (uiCheckFrame == 40)
        keyEvent(sf::Keyboard::Y, true);
      if (uiCheckFrame == 41) {
        uiRedo = world.getParticle(40, 30).matId == db.getId("Stone");
        tool = 18;
      }
      if (uiCheckFrame == 45)
        keyEvent(sf::Keyboard::C, true);
      if (uiCheckFrame == 46)
        keyEvent(sf::Keyboard::R, false);
      if (uiCheckFrame == 47)
        mouseEvent(sf::Event::MouseButtonPressed, pointerFor(75, 30));
      if (uiCheckFrame == 48)
        mouseEvent(sf::Event::MouseButtonReleased, pointerFor(75, 30));
      if (uiCheckFrame == 49) {
        uiCopy = clipboard.width == 17 && clipboard.height == 13 &&
                 world.getParticle(75, 30).matId == db.getId("Stone");
        tool = 0;
        buildShape = 0;
        uiCheckPointer = {640, 300};
      }
      if (uiCheckFrame == 50)
        preferences.uiScale = 1.25f;
      if (uiCheckFrame == 53) {
        preferences.uiScale = 1.5f;
        tool = 9;
        window.setSize({960, 640});
        window.setView(sf::View(sf::FloatRect(0, 0, 960, 640)));
      }
      if (uiCheckFrame == 56) {
        preferences.uiScale = 1;
        tool = 0;
        window.setSize({1280, 720});
        window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
        preferences.favorites = {db.getId("Stone"), db.getId("Water"), db.getId("Resin")};
        uiCheckPointer = {155, 169};
      }
      if (uiCheckFrame == 57)
        mouseEvent(sf::Event::MouseButtonPressed, {155, 169});
      if (uiCheckFrame == 58)
        mouseEvent(sf::Event::MouseButtonReleased, {155, 169});
      if (uiCheckFrame == 59)
        uiFavorites = paletteState.favoritesOnly;
      if (uiCheckFrame == 61)
        keyEvent(sf::Keyboard::Home, false);
      if (uiCheckFrame == 63) {
        const auto a = pointerFor(40, 30), b = pointerFor(91, 46);
        const auto bar = LaboratoryHud::hotbarBounds(
            ImVec2(float(window.getSize().x), float(window.getSize().y)), hudState());
        uiFramed = a.x > sideBounds(false).max.x && b.x < sideBounds(true).min.x && a.y > 82 &&
                   b.y < bar.min.y;
      }
      if (objectsUiCheck) {
        if (uiCheckFrame == 65) {
          world.resize(256, 192);
          world.createLaboratory();
          zoom = 1;
          pan = {0, 0};
          paused = true;
          tool = 27;
          paletteState.objectTab = true;
          paletteState.favoritesOnly = false;
          const auto &item = SandboxObjects::definition(SandboxObjects::Kind::Chair);
          sandboxSettings.objectKind = int(item.kind);
          sandboxSettings.objectWidth = item.width;
          sandboxSettings.objectHeight = item.height;
          objectStampKey.fill(-1);
          uiObjectBefore = world.getStats().particles;
          uiCheckPointer = pointerFor(100, 110);
        }
        if (uiCheckFrame == 66) {
          sf::Event e{};
          e.type = sf::Event::MouseWheelScrolled;
          e.mouseWheelScroll.delta = 8;
          const auto point = pointerFor(100, 110);
          e.mouseWheelScroll.x = point.x;
          e.mouseWheelScroll.y = point.y;
          injectedEvents.push_back(e);
        }
        if (uiCheckFrame == 67) {
          const auto &native = SandboxObjects::definition(SandboxObjects::Kind::Chair);
          uiCheckPassed = uiCheckPassed && sandboxSettings.objectWidth == native.width &&
                          sandboxSettings.objectHeight == native.height;
          refreshObjectStamp();
          uiCheckPassed = uiCheckPassed && objectStamp.width == native.width &&
                          objectStamp.height == native.height;
          mouseEvent(sf::Event::MouseButtonPressed, pointerFor(100, 110));
        }
        if (uiCheckFrame == 68)
          mouseEvent(sf::Event::MouseButtonReleased, pointerFor(100, 110));
        if (uiCheckFrame == 69)
          uiObjectPlaced = world.getStats().particles > uiObjectBefore;
        if (uiCheckFrame == 70)
          keyEvent(sf::Keyboard::Z, true);
        if (uiCheckFrame == 71)
          uiObjectUndo = world.getStats().particles == uiObjectBefore;
        if (uiCheckFrame == 72)
          keyEvent(sf::Keyboard::Y, true);
        if (uiCheckFrame == 74)
          keyEvent(sf::Keyboard::R, false);
        if (uiCheckFrame == 75) {
          sandboxSettings.objectKind = int(SandboxObjects::Kind::Human);
          objectStampKey.fill(-1);
          uiCheckPointer = pointerFor(160, 100);
        }
        if (uiCheckFrame == 77)
          mouseEvent(sf::Event::MouseButtonPressed, pointerFor(160, 100));
        if (uiCheckFrame == 78)
          mouseEvent(sf::Event::MouseButtonReleased, pointerFor(160, 100));
        if (uiCheckFrame == 79) {
          uiHuman = std::any_of(world.getParticles().begin(), world.getParticles().end(),
                                [](const auto &p) { return p.assemblyId != 0; });
          tool = 29;
          sandboxSettings.weaponKind = 0;
          uiCheckPointer = pointerFor(110, 80);
        }
        if (uiCheckFrame == 81 || uiCheckFrame == 83) {
          sf::Event e{};
          e.type =
              uiCheckFrame == 81 ? sf::Event::MouseButtonPressed : sf::Event::MouseButtonReleased;
          e.mouseButton.button = sf::Mouse::Right;
          e.mouseButton.x = uiCheckPointer.x;
          e.mouseButton.y = uiCheckPointer.y;
          injectedEvents.push_back(e);
        }
        if (uiCheckFrame == 84) {
          uiWeapon = weaponEquipped && world.isDragging();
          uiCheckPointer = pointerFor(160, 100);
        }
        if (uiCheckFrame == 85)
          mouseEvent(sf::Event::MouseButtonPressed, pointerFor(160, 100));
        if (uiCheckFrame == 93)
          mouseEvent(sf::Event::MouseButtonReleased, pointerFor(160, 100));
        if (uiCheckFrame == 94) {
          uiShot = world.getProjectileSystem().ammo(ProjectileSystem::Weapon::Pistol) < 120;
          world.endDrag();
          weaponEquipped = false;
          weaponFiring = false;
          tool = 7;
          paused = true;
          for (int y = 0; y < world.getHeight(); ++y)
            for (int x = 0; x < world.getWidth(); ++x)
              if (world.getParticle(x, y).assemblyId) {
                world.electrify(x, y, 18, 1600);
                y = world.getHeight();
                break;
              }
          world.update(World::fixedTimeStep());
          uiCheckPointer = pointerFor(160, 100);
        }
        if (uiCheckFrame == 97) {
          window.setSize({1920, 1080});
          window.setView(sf::View(sf::FloatRect(0, 0, 1920, 1080)));
        }
        if (uiCheckFrame == 99) {
          window.setSize({960, 640});
          window.setView(sf::View(sf::FloatRect(0, 0, 960, 640)));
        }
        if (humanUseCheck) {
          if (uiCheckFrame == 103) {
            window.setSize({1280, 720});
            window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
            preferences.uiScale = 1;
            world.resize(128, 128);
            world.createLaboratory();
            world.spawnHuman(64, 30);
            world.update(World::fixedTimeStep());
            paused = true;
            zoom = 1;
            pan = {0, 0};
            tool = 30;
            world.getParticleRef(61, 40).damage = .8f;
            world.update(World::fixedTimeStep());
            uiHandParticles = world.getStats().particles;
            uiCheckPointer = pointerFor(64, 40);
          }
          if (uiCheckFrame == 105)
            mouseEvent(sf::Event::MouseButtonPressed, pointerFor(64, 40));
          if (uiCheckFrame == 106)
            mouseEvent(sf::Event::MouseButtonReleased, pointerFor(64, 40));
          if (uiCheckFrame == 107)
            uiHeal = world.getParticle(61, 40).damage < .8f && !world.getAnatomy().views().empty();
          if (uiCheckFrame == 108)
            keyEvent(sf::Keyboard::G, false);
          if (uiCheckFrame == 109)
            mouseEvent(sf::Event::MouseButtonPressed, pointerFor(64, 33));
          if (uiCheckFrame == 110)
            mouseEvent(sf::Event::MouseMoved, pointerFor(66, 32));
          if (uiCheckFrame == 111)
            mouseEvent(sf::Event::MouseButtonReleased, pointerFor(66, 32));
          if (uiCheckFrame == 112) {
            sf::Event release{};
            release.type = sf::Event::KeyReleased;
            release.key.code = sf::Keyboard::G;
            injectedEvents.push_back(release);
          }
          if (uiCheckFrame == 113) {
            uiHand = tool == 30 && !temporaryHand && !world.isDragging() &&
                     world.getStats().particles == uiHandParticles;
            tool = 7;
            paused = true;
            uiCheckPointer = pointerFor(64, 40);
          }
          if (uiCheckFrame == 117) {
            window.setSize({1920, 1080});
            window.setView(sf::View(sf::FloatRect(0, 0, 1920, 1080)));
          }
          if (uiCheckFrame == 119) {
            window.setSize({960, 640});
            window.setView(sf::View(sf::FloatRect(0, 0, 960, 640)));
          }
          if (uiCheckFrame == 121)
            preferences.uiScale = 1.5f;
          if (uiCheckFrame == 124) {
            preferences.uiScale = 1;
            tool = 30;
            keyEvent(sf::Keyboard::G, false);
          }
          if (uiCheckFrame == 125)
            keyEvent(sf::Keyboard::Escape, false);
          if (uiCheckFrame == 126)
            uiHand = uiHand && tool == 30 && !temporaryHand && screen == GameScreen::Playing &&
                     !world.isDragging();
          if (uiCheckFrame == 127)
            keyEvent(sf::Keyboard::G, false);
          if (uiCheckFrame == 128) {
            sf::Event lost{};
            lost.type = sf::Event::LostFocus;
            injectedEvents.push_back(lost);
          }
          if (uiCheckFrame == 129)
            uiHand = uiHand && tool == 30 && !temporaryHand && !world.isDragging();
          if (uiCheckFrame == 130) {
            window.setSize({1280, 720});
            window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
            preferences.uiScale = 1;
            world.resize(128, 128);
            world.createLaboratory(721);
            uiStanding = world.spawnHuman(64, 72);
            paused = true;
            tool = 7;
            zoom = 1;
            pan = {0, 0};
            for (int step = 0; step < 240; ++step)
              world.update(World::fixedTimeStep());
            const auto &rigid = world.getRigidBodies();
            uiStanding = uiStanding && rigid.connections().size() == 12;
            bool torsoFound = false;
            for (std::size_t b = 0; b < rigid.bodyCount(); ++b) {
              const auto &body = rigid.body(b);
              if (body.cells.empty() || !body.cells.front().particle.assemblyId)
                continue;
              uiStanding = uiStanding && !body.anchored && std::isfinite(body.x) &&
                           std::isfinite(body.y) && std::isfinite(body.angle);
              if (body.cells.front().particle.partId == 2) {
                torsoFound = true;
                uiStandingTorsoY = body.y;
                uiStanding = uiStanding && std::abs(body.angle) < .35f && body.y < 98;
                std::cout << "Native standing angle=" << body.angle << " y=" << body.y
                          << " links=" << rigid.connections().size() << '\n';
                inspectedHuman = body.cells.front().particle.assemblyId;
                frameExperiment();
                uiCheckPointer = pointerFor(int(std::round(body.x)), int(std::round(body.y)));
              }
            }
            const auto *human = world.getAnatomy().view(inspectedHuman);
            uiStanding =
                uiStanding && torsoFound && human && human->supported && human->vitality > .5f;
          }
          if (uiCheckFrame == 132) {
            std::vector<Construction::Point> cut;
            for (int y = 0; y < world.getHeight(); ++y)
              for (int x = 0; x < world.getWidth(); ++x) {
                const auto particle = world.getParticle(x, y);
                if (particle.assemblyId == inspectedHuman &&
                    (particle.partId == 8 || particle.partId == 10))
                  cut.push_back({x, y});
              }
            uiLimbLoss = !cut.empty() && Construction::paintAtomic(world, cut, 0, false, true);
            for (int step = 0; step < 240; ++step)
              world.update(World::fixedTimeStep());
            const auto *human = world.getAnatomy().view(inspectedHuman);
            uiLimbLoss = uiLimbLoss && human && !human->parts[7].present &&
                         !human->parts[9].present && !human->supported &&
                         human->y > uiStandingTorsoY + 8;
            if (human) {
              std::cout << "Native limb loss y=" << human->y << " supported=" << human->supported
                        << '\n';
              frameExperiment();
              uiCheckPointer = pointerFor(int(std::round(human->x)), int(std::round(human->y)));
            }
          }
        }
      }
    }
    if (laboratoryUiCheck && (uiCheckFrame == 2 || uiCheckFrame == 3 || uiCheckFrame == 4)) {
      sf::Event wheel{};
      wheel.type = sf::Event::MouseWheelScrolled;
      wheel.mouseWheelScroll.wheel = sf::Mouse::VerticalWheel;
      wheel.mouseWheelScroll.delta = uiCheckFrame == 2 ? 3.f : uiCheckFrame == 3 ? 100.f : -100.f;
      wheel.mouseWheelScroll.x = 640;
      wheel.mouseWheelScroll.y = 360;
      injectedEvents.push_back(wheel);
    }
    if (laboratoryUiCheck && uiCheckFrame == 6) {
      sf::Event wheel{};
      wheel.type = sf::Event::MouseWheelScrolled;
      wheel.mouseWheelScroll.wheel = sf::Mouse::VerticalWheel;
      wheel.mouseWheelScroll.delta = 7;
      wheel.mouseWheelScroll.x = 640;
      wheel.mouseWheelScroll.y = 680;
      injectedEvents.push_back(wheel);
      sf::Event click{};
      click.type = sf::Event::MouseButtonPressed;
      click.mouseButton.button = sf::Mouse::Left;
      click.mouseButton.x = 640;
      click.mouseButton.y = 25;
      injectedEvents.push_back(click);
    }
    auto nextEvent = [&] {
      if (!injectedEvents.empty()) {
        event = injectedEvents.front();
        injectedEvents.pop_front();
        return true;
      }
      while (window.pollEvent(event)) {
        if (!laboratoryUiCheck || event.type == sf::Event::Closed ||
            event.type == sf::Event::Resized)
          return true;
      }
      return false;
    };
    while (nextEvent()) {
      ImGui::SFML::ProcessEvent(window, event);
      if (event.type == sf::Event::Closed)
        window.close();
      if (event.type == sf::Event::Resized) {
        window.setView(sf::View(sf::FloatRect(0, 0, static_cast<float>(event.size.width),
                                              static_cast<float>(event.size.height))));
      }
      if (physicsBenchmark)
        continue;
      if (event.type == sf::Event::KeyPressed && !ImGui::GetIO().WantCaptureKeyboard) {
        const int previousTool = tool;
        if (event.key.code == sf::Keyboard::Escape) {
          if (temporaryHand) {
            tool = previousHandTool;
            temporaryHand = false;
            status = "Mão temporária solta";
          } else if (weaponEquipped) {
            weaponEquipped = false;
            weaponFiring = false;
            status = "Arma solta no cenário";
          } else if (connectionPending) {
            connectionPending = false;
            status = "Ligação cancelada";
          } else if (buildGesture) {
            buildGesture = false;
            paused = buildWasPaused;
          } else if (tool == 19) {
            tool = 18;
            paused = true;
          } else if (aiming) {
            aiming = false;
            aimFiring = false;
          } else if (screen == GameScreen::Playing) {
            screen = GameScreen::PauseMenu;
            paused = true;
            refreshSaves();
          } else if (screen == GameScreen::PauseMenu) {
            screen = GameScreen::Playing;
          }
          world.endDrag();
          dragging = false;
          stroking = false;
          panning = false;
        } else if (screen == GameScreen::Playing) {
          const bool control = event.key.control;
          if (control && event.key.code == sf::Keyboard::C)
            copySelection();
          else if (control && event.key.code == sf::Keyboard::V && !clipboard.empty()) {
            tool = 19;
            paused = true;
          } else if (tool == 19 && event.key.code == sf::Keyboard::R)
            Construction::rotateClockwise(clipboard);
          else if (tool == 27 && event.key.code == sf::Keyboard::R) {
            refreshObjectStamp();
            if (static_cast<SandboxObjects::Kind>(sandboxSettings.objectKind) !=
                SandboxObjects::Kind::Human)
              Construction::rotateClockwise(objectStamp);
          } else if (control && event.key.code == sf::Keyboard::S)
            saveFile(false);
          else if (control && event.key.code == sf::Keyboard::O)
            openFile();
          else if (control && event.key.code == sf::Keyboard::Z)
            event.key.shift ? redo() : undo();
          else if (control && event.key.code == sf::Keyboard::Y)
            redo();
          else if (event.key.code == sf::Keyboard::Space)
            paused = !paused;
          else if (event.key.code == sf::Keyboard::F) {
            continuousFire = !continuousFire;
            status = continuousFire ? "Disparo continuo ativo" : "Disparo unico ativo";
          } else if (event.key.code == sf::Keyboard::N && paused)
            stepOnce = true;
          else if (event.key.code == sf::Keyboard::B)
            tool = 0;
          else if (event.key.code == sf::Keyboard::H)
            tool = 1;
          else if (event.key.code == sf::Keyboard::C)
            tool = 2;
          else if (event.key.code == sf::Keyboard::E)
            tool = 3;
          else if (event.key.code == sf::Keyboard::I)
            tool = 7;
          else if (event.key.code == sf::Keyboard::D)
            tool = 17;
          else if (event.key.code == sf::Keyboard::G && !temporaryHand) {
            previousHandTool = tool;
            temporaryHand = true;
            tool = 17;
            weaponEquipped = false;
            weaponFiring = false;
            status = "Mão temporária | solte G para voltar";
          } else if (event.key.code == sf::Keyboard::Tab)
            showPanel = !showPanel;
          else if (event.key.code == sf::Keyboard::Home) {
            frameExperiment();
          } else if (event.key.code == sf::Keyboard::LBracket)
            radius = std::max(1, radius - 1);
          else if (event.key.code == sf::Keyboard::RBracket)
            radius = std::min(35, radius + 1);
          else if (event.key.code == sf::Keyboard::F1) {
            preferences.tips = !preferences.tips;
            preferences.save();
          } else if (event.key.code == sf::Keyboard::F5)
            saveSlot();
          else if (event.key.code == sf::Keyboard::F9) {
            refreshSaves();
            if (!activeFile.empty())
              loadSlot(activeFile);
            else if (!saveSlots.empty())
              loadSlot(saveSlots.back());
          }
        }
        if (tool != previousTool) {
          if (temporaryHand && tool != 17)
            temporaryHand = false;
          if (buildGesture) {
            buildGesture = false;
            paused = buildWasPaused;
          }
          if (tool == 19)
            paused = true;
          connectionPending = false;
          stroking = false;
          aiming = false;
          aimFiring = false;
          world.endDrag();
          dragging = false;
        }
      }
      if (event.type == sf::Event::KeyReleased && event.key.code == sf::Keyboard::G &&
          temporaryHand) {
        world.endDrag();
        dragging = false;
        stroking = false;
        tool = previousHandTool;
        temporaryHand = false;
        status = "Ferramenta anterior restaurada";
      }
      if (event.type == sf::Event::MouseWheelScrolled && screen == GameScreen::Playing &&
          !ImGui::GetIO().WantCaptureMouse) {
        const sf::Vector2i pointer(event.mouseWheelScroll.x, event.mouseWheelScroll.y);
        if (!blocksCanvas(pointer) &&
            overCanvas(pointer, window.getSize(), panel, zoom, pan, world)) {
          if (!laboratoryUiCheck && (sf::Keyboard::isKeyPressed(sf::Keyboard::LControl) ||
                                     sf::Keyboard::isKeyPressed(sf::Keyboard::RControl)))
            zoomAt(event.mouseWheelScroll.delta, pointer, window.getSize(), panel, zoom, pan,
                   world);
          else if (!laboratoryUiCheck && (sf::Keyboard::isKeyPressed(sf::Keyboard::LShift) ||
                                          sf::Keyboard::isKeyPressed(sf::Keyboard::RShift)))
            radius = std::clamp(radius + static_cast<int>(std::round(event.mouseWheelScroll.delta)),
                                1, 35);
          else if (tool == 1 || tool == 2)
            thermalIntensity =
                std::clamp(thermalIntensity + event.mouseWheelScroll.delta * .025f, .02f, 1.f);
          else if (tool == 20)
            sandboxSettings.volts = std::clamp(
                sandboxSettings.volts + event.mouseWheelScroll.delta * 100.f, 0.f, 5000.f);
          else if (tool == 22)
            sandboxSettings.connectionStrengthKN = std::clamp(
                sandboxSettings.connectionStrengthKN + event.mouseWheelScroll.delta * 10.f, 1.f,
                1000.f);
          else if (tool == 29) {
            world.endDrag();
            weaponEquipped = false;
            weaponFiring = false;
            sandboxSettings.weaponKind = std::clamp(
                sandboxSettings.weaponKind + static_cast<int>(event.mouseWheelScroll.delta), 0, 2);
          } else if (tool == 27) {
          } else if ((tool >= 9 && tool <= 14) || tool == 17 || tool == 26)
            forceIntensity =
                std::clamp(forceIntensity + event.mouseWheelScroll.delta * 2.f, 1.f, 100.f);
          else
            radius = std::clamp(radius + static_cast<int>(std::round(event.mouseWheelScroll.delta)),
                                1, 35);
        }
      }
      if (event.type == sf::Event::MouseButtonPressed) {
        const sf::Vector2i pointer(event.mouseButton.x, event.mouseButton.y);
        if (screen == GameScreen::Playing && !ImGui::GetIO().WantCaptureMouse &&
            !blocksCanvas(pointer) &&
            overCanvas(pointer, window.getSize(), panel, zoom, pan, world)) {
          if ((tool == 18 || tool == 24 || ((tool == 0 || tool == 3) && buildShape > 0)) &&
              event.mouseButton.button == sf::Mouse::Left) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            buildStart = buildEnd = {cell.x, cell.y};
            buildGesture = true;
            selectionReady = false;
            buildWasPaused = paused;
            paused = true;
            stroking = false;
            world.endDrag();
            dragging = false;
          } else if (tool == 19 && event.mouseButton.button == sf::Mouse::Left) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            const Construction::Point origin{cell.x, cell.y};
            paused = true;
            stroking = false;
            if (Construction::canPaste(world, clipboard, origin)) {
              history.checkpoint(world);
              if (Construction::pasteAtomic(world, clipboard, origin))
                status = "Conjunto posicionado | Ctrl+Z desfaz a acao inteira";
            } else
              status = "Colagem bloqueada: obstaculo, ancora ou limite do laboratorio";
          } else if (tool == 29 && event.mouseButton.button == sf::Mouse::Right) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            const auto kind = static_cast<SandboxObjects::Kind>(
                static_cast<int>(SandboxObjects::Kind::Pistol) + sandboxSettings.weaponKind);
            const auto gun = SandboxObjects::makeStamp(kind);
            world.endDrag();
            weaponEquipped = false;
            weaponFiring = false;
            if (!gun.empty()) {
              const Construction::Cell *grip = &gun.cells.front();
              float closest = 1e9f;
              for (const auto &piece : gun.cells) {
                const float distance = std::pow(piece.x - gun.width * .28f, 2) +
                                       std::pow(piece.y - gun.height * .55f, 2);
                if (distance < closest) {
                  closest = distance;
                  grip = &piece;
                }
              }
              const Construction::Point position{cell.x - grip->x, cell.y - grip->y};
              if (Construction::canPaste(world, gun, position)) {
                history.checkpoint(world);
                Construction::pasteAtomic(world, gun, position);
                weaponGripWorld = {float(cell.x), float(cell.y)};
                weaponAngle = 0;
                weaponActiveKind = sandboxSettings.weaponKind;
                float tipY = 0;
                int tips = 0;
                for (const auto &piece : gun.cells)
                  if (piece.x == gun.width - 1) {
                    tipY += piece.y;
                    ++tips;
                  }
                muzzleLocal = {float(gun.width + 2 - grip->x),
                               (tips ? tipY / tips : gun.height * .5f) - grip->y};
                weaponEquipped = world.beginDrag(weaponGripWorld.x, weaponGripWorld.y, 100);
                if (weaponEquipped) {
                  const auto *body = world.getRigidBodies().bodyAt(world.getIndex(cell.x, cell.y));
                  if (body) {
                    weaponBodyId = body->id;
                    weaponGripLocal = {weaponGripWorld.x - body->x, weaponGripWorld.y - body->y};
                  } else {
                    world.endDrag();
                    weaponEquipped = false;
                  }
                }
                if (weaponEquipped) {
                  paused = false;
                  status = "Arma empunhada | mouse mira | esquerdo atira | Esc solta";
                }
              } else
                status = "Espaço insuficiente para empunhar a arma";
            }
          } else if (tool == 29 && event.mouseButton.button == sf::Mouse::Left) {
            if (weaponEquipped) {
              weaponFiring = true;
              paused = false;
              status = "Disparando | munição finita";
            } else
              status = "Clique direito no cenário para posicionar e empunhar a arma";
          } else if (tool == 7 && event.mouseButton.button == sf::Mouse::Left) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            inspectedHuman = world.getParticle(cell.x, cell.y).assemblyId;
          } else if (tool == 30 && event.mouseButton.button == sf::Mouse::Left) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            const auto target = world.getParticle(cell.x, cell.y);
            if (target.assemblyId)
              inspectedHuman = target.assemblyId;
            history.checkpoint(world);
            const int healed = world.healHuman(cell.x, cell.y, float(radius));
            status = healed ? "Feridas tratadas | partes perdidas permanecem separadas"
                            : "Aponte para tecido de um boneco";
            stroking = false;
          } else if (tool >= 20 && tool <= 27 && event.mouseButton.button == sf::Mouse::Left) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            stroking = false;
            if (tool == 22) {
              if (!connectionPending) {
                connectionStart = {float(cell.x), float(cell.y)};
                connectionPending = true;
                status = "Escolha o segundo ponto | Esc cancela";
              } else {
                history.checkpoint(world);
                const bool connected = world.connect(
                    static_cast<RigidBodySystem::ConnectionType>(sandboxSettings.connectionType),
                    connectionStart.x, connectionStart.y, float(cell.x), float(cell.y),
                    sandboxSettings.connectionStrengthKN * 1000.f);
                status = connected ? "Ligação criada | Ctrl+Z desfaz"
                                   : "Ligação inválida: escolha corpos diferentes ou um ponto fixo";
                connectionPending = false;
              }
            } else if (tool == 27) {
              refreshObjectStamp();
              const Construction::Point position{cell.x - objectStamp.width / 2,
                                                 cell.y - objectStamp.height / 2};
              if (Construction::canPaste(world, objectStamp, position)) {
                history.checkpoint(world);
                if (static_cast<SandboxObjects::Kind>(sandboxSettings.objectKind) ==
                    SandboxObjects::Kind::Human)
                  world.spawnHuman(cell.x, position.y, 1);
                else
                  Construction::pasteAtomic(world, objectStamp, position);
                status = "Objeto posicionado | Ctrl+Z desfaz a ação inteira";
              } else
                status = objectStamp.empty()
                             ? "Escolha um material sólido coeso"
                             : "Posição bloqueada por matéria ou limite do laboratório";
            } else {
              history.checkpoint(world);
              if (tool == 20) {
                world.electrify(cell.x, cell.y, float(radius),
                                sandboxSettings.volts * sandboxSettings.polarity);
                status = "Potencial elétrico aplicado";
              } else if (tool == 21) {
                world.discharge(cell.x, cell.y, float(radius));
                status = "Carga retirada da região";
              } else if (tool == 23) {
                world.disconnectAt(float(cell.x), float(cell.y), float(radius));
                status = "Ligações próximas removidas";
              } else if (tool == 25) {
                const auto points = SandboxObjects::drill({cell.x, cell.y}, radius);
                status = Construction::paintAtomic(world, points, 0, false, true)
                             ? "Perfuração aplicada | Ctrl+Z desfaz"
                             : "Perfuração bloqueada por âncora ou limite";
              } else if (tool == 26) {
                stroking = true;
                forceApplied = false;
                nextStrokeStep = world.getSimulationSteps();
              }
            }
          } else if (tool == 17 && event.mouseButton.button == sf::Mouse::Left) {
            const auto origin = originFor(window.getSize(), panel, zoom, pan, world);
            const float scale = scaleFor(window.getSize(), panel, zoom, world);
            history.checkpoint(world);
            dragging = world.beginDrag((pointer.x - origin.x) / scale - .5f,
                                       (pointer.y - origin.y) / scale - .5f, forceIntensity);
            if (dragging) {
              paused = false;
              status = "Arrastando corpo | roda ajusta forca";
            } else
              status = "Selecione um corpo solto para arrastar";
            stroking = false;
          } else if (aiming && event.mouseButton.button == sf::Mouse::Left) {
            history.checkpoint(world);
            aimFiring = true;
            nextAimStep = world.getSimulationSteps();
            if ((tool != 10 && tool != 11 && tool != 13) || (!continuousFire && tool != 13))
              fireAim();
          } else if (event.mouseButton.button == sf::Mouse::Right && tool >= FIRST_FORCE_TOOL &&
                     tool <= 14) {
            aiming = true;
            aimFiring = false;
            aimAnchorScreen = aimCursorScreen = pointer;
            aimAnchorWorld = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            stroking = false;
          } else if (event.mouseButton.button == sf::Mouse::Middle) {
            panning = true;
            panPrevious = pointer;
          } else if (event.mouseButton.button == sf::Mouse::Left &&
                     (sf::Keyboard::isKeyPressed(sf::Keyboard::LAlt) ||
                      sf::Keyboard::isKeyPressed(sf::Keyboard::RAlt))) {
            const auto cell = worldAt(pointer, window.getSize(), panel, zoom, pan, world);
            brush = world.getParticle(cell.x, cell.y).matId;
            tool = 0;
            status = std::string("Selecionado: ") + materialLabel(brush);
            picking = true;
          } else if (tool != 7 && tool != 17 && tool < 18 &&
                     (event.mouseButton.button == sf::Mouse::Left ||
                      event.mouseButton.button == sf::Mouse::Right)) {
            history.checkpoint(world);
            stroking = true;
            forceApplied = false;
            nextStrokeStep = world.getSimulationSteps();
            previous = sf::Vector2i(-1, -1);
          }
        }
      }
      if (event.type == sf::Event::MouseMoved && aiming)
        aimCursorScreen = sf::Vector2i(event.mouseMove.x, event.mouseMove.y);
      if (event.type == sf::Event::MouseMoved && buildGesture) {
        const auto cell = worldAt({event.mouseMove.x, event.mouseMove.y}, window.getSize(), panel,
                                  zoom, pan, world);
        buildEnd = {cell.x, cell.y};
      }
      if (event.type == sf::Event::MouseMoved && panning) {
        const sf::Vector2i current(event.mouseMove.x, event.mouseMove.y);
        pan.x += static_cast<float>(current.x - panPrevious.x);
        pan.y += static_cast<float>(current.y - panPrevious.y);
        panPrevious = current;
      }
      if (event.type == sf::Event::MouseButtonReleased) {
        if (event.mouseButton.button == sf::Mouse::Left && buildGesture) {
          const sf::Vector2i release(event.mouseButton.x, event.mouseButton.y);
          if (!blocksCanvas(release)) {
            const auto cell = worldAt(release, window.getSize(), panel, zoom, pan, world);
            buildEnd = {cell.x, cell.y};
            if (tool == 18) {
              selectionReady = true;
              status = "Selecao pronta | Ctrl+C copia | Ctrl+V cola | R gira a copia";
            } else {
              const auto points =
                  tool == 24
                      ? SandboxObjects::cut(buildStart, buildEnd, radius)
                      : Construction::shapeCells(static_cast<Construction::Shape>(buildShape - 1),
                                                 buildStart, buildEnd, buildFilled, radius);
              bool valid = !points.empty();
              for (const auto point : points)
                valid = valid && world.inBounds(point.x, point.y) &&
                        !world.getParticle(point.x, point.y).anchored &&
                        (tool == 3 || tool == 24 || world.getParticle(point.x, point.y).matId == 0);
              if (valid) {
                history.checkpoint(world);
                valid =
                    Construction::paintAtomic(world, points, tool == 3 || tool == 24 ? 0 : brush,
                                              false, tool == 3 || tool == 24);
              }
              status = valid ? "Forma aplicada | Ctrl+Z desfaz a acao inteira"
                             : "Forma bloqueada: obstaculo, ancora ou limite";
              paused = buildWasPaused;
            }
          } else if (tool != 18)
            paused = buildWasPaused;
          buildGesture = false;
        }
        if (event.mouseButton.button == sf::Mouse::Left) {
          weaponFiring = false;
          if (tool != 29) {
            world.endDrag();
            dragging = false;
          }
        }
        if (event.mouseButton.button == sf::Mouse::Middle)
          panning = false;
        if (event.mouseButton.button == sf::Mouse::Right) {
          aiming = false;
          aimFiring = false;
        }
        if (event.mouseButton.button == sf::Mouse::Left && aiming)
          aimFiring = false;
        if (event.mouseButton.button == sf::Mouse::Left ||
            event.mouseButton.button == sf::Mouse::Right) {
          stroking = false;
          forceApplied = false;
          picking = false;
          previous = sf::Vector2i(-1, -1);
        }
      }
      if (event.type == sf::Event::LostFocus) {
        if (temporaryHand) {
          tool = previousHandTool;
          temporaryHand = false;
          status = "Mão temporária solta";
        }
        if (buildGesture) {
          buildGesture = false;
          paused = buildWasPaused;
        }
        world.endDrag();
        dragging = false;
        stroking = false;
        picking = false;
        panning = false;
        aiming = false;
        aimFiring = false;
        weaponEquipped = false;
        weaponFiring = false;
      }
    }
    if (laboratoryUiCheck) {
      if (uiCheckFrame == 2)
        uiCheckPassed = uiCheckPassed && forceIntensity == 26 && radius == 4 && !aiming;
      if (uiCheckFrame == 3)
        uiCheckPassed = uiCheckPassed && forceIntensity == 100;
      if (uiCheckFrame == 4)
        uiCheckPassed = uiCheckPassed && forceIntensity == 1;
      if (uiCheckFrame == 5)
        forceIntensity = 26;
      if (uiCheckFrame == 6)
        uiCheckPassed = uiCheckPassed && forceIntensity == 26 && !stroking;
      if (uiCheckFrame >= 2 && uiCheckFrame <= 6 && !uiCheckPassed)
        std::cerr << "UI wheel failure frame=" << uiCheckFrame << " force=" << forceIntensity
                  << " radius=" << radius << " tool=" << tool
                  << " capture=" << ImGui::GetIO().WantCaptureMouse << '\n';
    }
    if (screen != GameScreen::Playing && temporaryHand) {
      world.endDrag();
      dragging = false;
      tool = previousHandTool;
      temporaryHand = false;
    }
    if (laboratoryUiCheck) {
      sf::Event focused{};
      focused.type = sf::Event::GainedFocus;
      ImGui::SFML::ProcessEvent(window, focused);
      sf::Event moved{};
      moved.type = sf::Event::MouseMoved;
      ImGui::SFML::ProcessEvent(window, moved);
      ImGui::SFML::Update(uiCheckPointer, sf::Vector2f(window.getSize()), frame);
    } else {
      ImGui::SFML::Update(window, frame);
    }

    const sf::Vector2u size = window.getSize();
    if (showPanel && screen == GameScreen::Playing) {
      ImGui::SetNextWindowPos(ImVec2(10, 8), ImGuiCond_Always);
      ImGui::SetNextWindowSize(ImVec2(std::max(380.f, size.x - 20.f), 64 * preferences.uiScale),
                               ImGuiCond_Always);
      ImGui::Begin("Laboratorio##hud", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
      pixelWindow();
      ImGui::SetWindowFontScale(preferences.uiScale);
      ImGui::TextColored(ImVec4(.65f, .94f, .83f, 1), "MATTERBLOOM");
      ImGui::SameLine();
      ImGui::TextDisabled("LAB");
      ImGui::SameLine(240);
      if (pixelButton(paused ? "JOGAR" : "PAUSAR", ImVec2(92, 30), !paused))
        paused = !paused;
      ImGui::SameLine();
      if (pixelButton("MENU", ImVec2(66, 30))) {
        paused = true;
        screen = GameScreen::PauseMenu;
        world.endDrag();
        dragging = false;
        refreshSaves();
      }
      ImGui::SameLine();
      if (pixelButton("AJUSTES", ImVec2(88, 30), showSettings))
        showSettings = !showSettings;
      ImGui::SameLine();
      if (pixelButton(preferences.uiScale > 1 ? "ITENS" : "CATÁLOGO", ImVec2(110, 30),
                      preferences.showMaterials)) {
        preferences.showMaterials = !preferences.showMaterials;
        if (!laboratoryUiCheck)
          preferences.save();
      }
      ImGui::SameLine();
      if (pixelButton(preferences.uiScale > 1 ? "LAB." : "BANCADA", ImVec2(100, 30),
                      preferences.showEnvironment)) {
        preferences.showEnvironment = !preferences.showEnvironment;
        if (!laboratoryUiCheck)
          preferences.save();
      }
      ImGui::SameLine();
      ImGui::TextDisabled("%.0f FPS", fps);
      ImGui::SetCursorPos(ImVec2(12, 35 * preferences.uiScale));
      if (ImGui::SmallButton("Enquadrar [Home]"))
        frameExperiment();
      ImGui::End();
      if (preferences.showMaterials) {
        const auto bounds = sideBounds(false);
        ImGui::SetNextWindowPos(bounds.min, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y),
                                 ImGuiCond_Always);
        ImGui::Begin("Materiais##hud", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        pixelWindow();
        ImGui::SetWindowFontScale(preferences.uiScale);
        if (ImGui::SmallButton("Materiais##tab"))
          paletteState.objectTab = false;
        ImGui::SameLine();
        if (ImGui::SmallButton("Objetos##tab"))
          paletteState.objectTab = true;
        if (paletteState.objectTab) {
          sandboxSettings.tool = tool;
          if (LaboratoryHud::drawObjectPalette(paletteState, sandboxSettings,
                                               preferences.uiScale)) {
            tool = sandboxSettings.tool;
            objectStampKey.fill(-1);
            world.endDrag();
            weaponEquipped = false;
            weaponFiring = false;
          }
        } else if (LaboratoryHud::drawMaterialPalette(
                       std::begin(MATERIALS), std::end(MATERIALS), db, paletteState, brush,
                       [&](int id) { return preferences.isFavorite(id); },
                       [&](int id) { preferences.toggleFavorite(id); }, preferences.uiScale,
                       false)) {
          if (tool != 9 && tool != 12 && tool != 27)
            tool = 0;
        }
        ImGui::End();
      }
      if (preferences.showEnvironment) {
        const auto bounds = sideBounds(true);
        ImGui::SetNextWindowPos(bounds.min, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y),
                                 ImGuiCond_Always);
        ImGui::Begin("Controles##laboratorio", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
        pixelWindow();
        ImGui::SetWindowFontScale(preferences.uiScale);
        ImGui::TextColored(ImVec4(.59f, .85f, 1, 1), "BANCADA DE EXPERIMENTOS");
        const char *sizes[] = {"128 x 128", "256 x 256", "512 x 512",
                               "512 x 768", "768 x 768", "1024 x 768"};
        ImGui::SetNextItemWidth(135);
        ImGui::Combo("Dimensoes", &generationDimensions, sizes, IM_ARRAYSIZE(sizes));
        tooltip("Tamanho da nova bancada em celulas. Padrao 256 x 256. Aplica ao criar um novo "
                "laboratorio; saves mantem suas dimensoes.");
        const char *experiments[] = {"Vazio",          "Equilibrio e apoio", "Escoamento",
                                     "Gases",          "Materia e luz",      "Impacto na agua",
                                     "Bacia de areia", "Agua doce e salgada"};
        ImGui::SetNextItemWidth(135);
        ImGui::Combo("Experimento", &initialExperiment, experiments, IM_ARRAYSIZE(experiments));
        if (pixelButton("NOVO LABORATORIO", ImVec2(230, 29)))
          generateWorld();
        ImGui::Separator();
        float wind = world.wind * 5.f;
        if (ImGui::SliderFloat("Vento", &wind, -200.f, 200.f, "%.1f m/s"))
          world.wind = wind / 5.f;
        tooltip("Velocidade horizontal do ar. Vento positivo sopra para a direita e aplica forca "
                "aos corpos expostos.");
        const char *qualities[] = {"Leve (CPU)", "Shaders", "Shaders + luz"};
        ImGui::SetNextItemWidth(135);
        if (ImGui::Combo("Graficos", &preferences.graphicsQuality, qualities,
                         IM_ARRAYSIZE(qualities))) {
          world.setGraphicsQuality(preferences.graphicsQuality);
          preferences.save();
        }
        const int renderModes[] = {0, 1, 5, 6, 7};
        const char *views[] = {"Normal", "Temperatura", "Pressao", "Tensoes", "Velocidade"};
        int selectedView = 0;
        for (int i = 0; i < 5; ++i)
          if (renderModes[i] == view)
            selectedView = i;
        ImGui::SetNextItemWidth(135);
        if (ImGui::Combo("Visualizar", &selectedView, views, 5)) {
          view = renderModes[selectedView];
          world.renderMode = static_cast<World::RenderMode>(view);
        }
        ImGui::Checkbox("Preencher tela", &fillCanvas);
        if (ImGui::CollapsingHeader("Propriedades do material")) {
          const auto &def = db.getMaterial(brush);
          ImGui::TextWrapped("%s", materialLabel(brush));
          ImGui::Text("Densidade relativa %.2f", def.density);
          ImGui::Text("Viscosidade %.0f%% | Coesao %.0f%%", def.viscosity * 100,
                      def.cohesion * 100);
          ImGui::Text("Condutividade termica %.0f%%", def.thermalConductivity * 100);
          ImGui::TextWrapped("%s", def.description.c_str());
        }
        if (pixelButton("Salvar", ImVec2(110, 27)))
          saveFile(false);
        ImGui::SameLine();
        if (pixelButton("Abrir", ImVec2(110, 27)))
          openFile();
        if (pixelButton("Desfazer", ImVec2(110, 27)))
          undo();
        ImGui::SameLine();
        if (pixelButton("Refazer", ImVec2(110, 27)))
          redo();
        ImGui::TextDisabled("%zu celulas | %zu corpos", stats.particles,
                            world.getRigidBodies().bodyCount());
        ImGui::TextDisabled("Fisica %.1f ms | Render %.1f ms", simulationMs, graphicsMs);
        const auto &timings = world.getStepTimings();
        ImGui::TextDisabled("Vento %.1f | Eletr. %.1f ms", timings.windMs, timings.electricMs);
        if (world.getAnatomy().stats().humans || !world.getProjectileSystem().projectiles().empty())
          ImGui::TextDisabled("Bonecos %.1f | Proj. %.1f ms", timings.anatomyMs,
                              timings.projectileMs);
        ImGui::TextDisabled("%.0f passos/s", effectiveTicksPerSecond);
        ImGui::TextWrapped("%s", status.c_str());
        ImGui::End();
      }
      auto compact = hudState();
      const auto actions = LaboratoryHud::drawHotbar(ImVec2(float(size.x), float(size.y)), compact);
      if (actions.toolChanged) {
        temporaryHand = false;
        weaponEquipped = false;
        weaponFiring = false;
        connectionPending = false;
        world.endDrag();
        dragging = false;
        aiming = false;
        aimFiring = false;
        stroking = false;
        buildGesture = false;
      }
      if (sandboxSettings.weaponKind != compact.weaponKind) {
        world.endDrag();
        weaponEquipped = false;
        weaponFiring = false;
      }
      if (compact.tool == 27 && tool != 27) {
        paletteState.objectTab = true;
        preferences.showMaterials = true;
      }
      sandboxSettings = compact;
      const auto &saved = preferences.sandbox;
      if (saved.volts != compact.volts || saved.polarity != compact.polarity ||
          saved.connectionType != compact.connectionType ||
          saved.connectionStrengthKN != compact.connectionStrengthKN ||
          saved.objectKind != compact.objectKind || saved.objectWidth != compact.objectWidth ||
          saved.objectHeight != compact.objectHeight || saved.weaponKind != compact.weaponKind) {
        preferences.sandbox = compact;
        if (!laboratoryUiCheck && !physicsBenchmark && !physicsCheck)
          preferences.save();
      }
      tool = compact.tool;
      radius = compact.radius;
      buildShape = compact.shape;
      forceIntensity = compact.force;
      forceAngle = compact.angle;
      thermalIntensity = compact.thermal;
      continuousFire = compact.continuous;
      buildFilled = compact.filled;
      if (actions.reloadRequested) {
        history.checkpoint(world);
        world.reloadWeapon(static_cast<ProjectileSystem::Weapon>(sandboxSettings.weaponKind));
        status = "Novo lote de cartuchos fornecido pelo jogador";
      }
      if (actions.copyRequested)
        copySelection();
      if (actions.rotateRequested)
        Construction::rotateClockwise(clipboard);
      if (actions.cancelRequested) {
        tool = 18;
        buildGesture = false;
      }
    }

    if (preferences.toolStrength != forceIntensity) {
      preferences.toolStrength = forceIntensity;
      if (!laboratoryUiCheck && !physicsCheck && !physicsBenchmark)
        preferences.save();
    }
    if (screen != GameScreen::Playing) {
      const bool mainMenu = screen == GameScreen::MainMenu;
      const float menuWidth = std::min(440.0f, size.x - 32.0f);
      const float menuHeight = std::min(650.0f, size.y - 42.0f);
      ImGui::SetNextWindowPos(ImVec2((size.x - menuWidth) * 0.5f, (size.y - menuHeight) * 0.5f),
                              ImGuiCond_Always);
      ImGui::SetNextWindowSize(ImVec2(menuWidth, menuHeight), ImGuiCond_Always);
      ImGui::Begin(mainMenu ? "Inicio##menu" : "Pausa##menu", nullptr,
                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                       ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse);
      pixelWindow();
      ImGui::Spacing();
      ImGui::TextColored(ImVec4(0.63f, 0.95f, 0.76f, 1), "MATTERBLOOM");
      ImGui::TextDisabled("VERSAO 1.1.0");
      ImGui::TextWrapped(
          "Experimente com materia, movimento, equilibrio e fluidos no laboratorio.");
      ImGui::Checkbox("Som", &audio.enabled);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(200.0f);
      ImGui::SliderFloat("Volume", &audio.volume, 0.0f, 70.0f, "%.0f %%");
      if (pixelButton("CONFIGURACOES DE FISICA E VIDEO", ImVec2(menuWidth - 32.0f, 28.0f)))
        showSettings = !showSettings;
      ImGui::Separator();
      if (pixelButton(mainMenu ? "ENTRAR NO LABORATORIO" : "CONTINUAR JOGO",
                      ImVec2(menuWidth - 32.0f, 38.0f))) {
        screen = GameScreen::Playing;
        paused = false;
      }
      const char *sizes[] = {"128 x 128", "256 x 256", "512 x 512",
                             "512 x 768", "768 x 768", "1024 x 768"};
      ImGui::Combo("Dimensoes", &generationDimensions, sizes, IM_ARRAYSIZE(sizes));
      tooltip("Tamanho da nova bancada em celulas. Padrao 256 x 256. Aplica ao criar um novo "
              "laboratorio; saves mantem suas dimensoes.");
      if (pixelButton("NOVO LABORATORIO", ImVec2(menuWidth - 32, 35)))
        generateWorld();
      ImGui::Separator();
      ImGui::TextColored(ImVec4(0.75f, 0.88f, 1.0f, 1.0f), "EXPERIMENTOS SALVOS");
      ImGui::InputText("Nome do save", slotName, sizeof(slotName));
      if (pixelButton("SALVAR NESTE SLOT", ImVec2(menuWidth - 32.0f, 32.0f)))
        saveSlot();
      if (pixelButton("Abrir arquivo...", ImVec2(182, 30)))
        openFile();
      ImGui::SameLine();
      if (pixelButton("Atualizar lista", ImVec2(180, 30)))
        refreshSaves();
      ImGui::BeginChild("lista-de-mundos", ImVec2(0, 116), true);
      if (saveSlots.empty())
        ImGui::TextDisabled("Nenhum experimento salvo na pasta saves/");
      for (const auto &path : saveSlots)
        if (ImGui::Selectable(path.filename().u8string().c_str()))
          loadSlot(path);
      ImGui::EndChild();
      ImGui::TextWrapped("%s", status.c_str());
      ImGui::Separator();
      if (!mainMenu && pixelButton("Voltar ao menu principal", ImVec2(240, 30))) {
        screen = GameScreen::MainMenu;
        paused = true;
      }
      if (pixelButton("SAIR DO JOGO", ImVec2(menuWidth - 32.0f, 30.0f)))
        window.close();
      ImGui::End();
    }

    if (showSettings) {
      static sf::Vector2u settingsViewport(0, 0);
      const bool viewportChanged = settingsViewport.x != size.x || settingsViewport.y != size.y;
      settingsViewport = size;
      const auto settingsCondition = viewportChanged ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
      const float settingsWidth = std::min(482.0f, size.x - 32.0f);
      ImGui::SetNextWindowPos(
          ImVec2((size.x - settingsWidth) * 0.5f, std::max(28.0f, (size.y - 590.0f) * 0.5f)),
          settingsCondition);
      ImGui::SetNextWindowSize(ImVec2(settingsWidth, std::min(590.0f, size.y - 50.0f)),
                               settingsCondition);
      ImGui::Begin("Configuracoes##simulador", &showSettings, ImGuiWindowFlags_NoCollapse);
      pixelWindow();
      ImGui::TextColored(ImVec4(0.63f, 0.95f, 0.76f, 1), "PAINEL DE SIMULACAO");
      ImGui::Separator();
      bool tuningChanged = false;
      auto &tuning = preferences.tuning;
      if (ImGui::CollapsingHeader("FISICA E TEMPO", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(200.0f);
        tuningChanged |= ImGui::SliderFloat("Tempo global", &tuning.speed, 0.10f, 3.00f, "%.2fx");
        tooltip("1x e a velocidade normal; faixa 0.10-3x. Altera o tempo do mundo, mantendo passos "
                "fisicos de 1/60 s.");
        ImGui::SetNextItemWidth(200.0f);
        tuningChanged |=
            ImGui::SliderFloat("Gravidade dos solidos", &tuning.gravity, 0.10f, 2.0f, "%.2fx");
        tooltip("Altera a aceleracao de pedras, concreto e materiais granulares.");
        ImGui::SetNextItemWidth(200.0f);
        tuningChanged |= ImGui::SliderInt("Agendamento (Hz)", &tuning.physicsHz, 20, 120);
        tooltip("20-120 lotes/s simulado; padrao 60. Os lotes sao divididos em passos fisicos de "
                "1/60 s. A frequencia nao altera a velocidade nem a resolucao fisica.");
        ImGui::SetNextItemWidth(200.0f);
        tuningChanged |= ImGui::SliderInt("Passos/quadro", &tuning.maxUpdatesPerFrame, 1, 8);
        tooltip("1-8 passos fisicos por quadro; padrao 3. O orcamento CPU e verificado entre "
                "passos. A divida de tempo e preservada quando o limite e atingido.");
        ImGui::SetNextItemWidth(200.0f);
        tuningChanged |=
            ImGui::SliderFloat("Orcamento CPU (ms)", &tuning.frameBudgetMs, 2.0f, 25.0f, "%.0f ms");
        tooltip("2-25 ms por quadro; padrao 10 ms. Verificado entre passos completos. Um passo "
                "isolado pode exceder este tempo.");
        ImGui::TextDisabled("Motor: %.1f ms/quadro | %.0f passos/s", simulationMs,
                            effectiveTicksPerSecond);
      }
      if (ImGui::CollapsingHeader("VIDEO E PIXEL ART", ImGuiTreeNodeFlags_DefaultOpen)) {
        int interfaceScale = preferences.uiScale < 1.125f   ? 0
                             : preferences.uiScale < 1.375f ? 1
                                                            : 2;
        const char *interfaceScales[] = {"100%", "125%", "150%"};
        ImGui::SetNextItemWidth(150);
        if (ImGui::Combo("Escala da interface", &interfaceScale, interfaceScales, 3)) {
          preferences.uiScale = 1.f + .25f * interfaceScale;
          preferences.save();
        }
        tooltip("Tamanho dos controles; independente do zoom do laboratorio. Padrao 100%.");
        const char *qualities[] = {"Leve (CPU)", "Shaders", "Shaders + luz avancada"};
        ImGui::SetNextItemWidth(200.0f);
        if (ImGui::Combo("Qualidade", &preferences.graphicsQuality, qualities,
                         IM_ARRAYSIZE(qualities))) {
          world.setGraphicsQuality(preferences.graphicsQuality);
          tuningChanged = true;
        }
        tuningChanged |= ImGui::Checkbox("Luz difusa de fontes quentes", &tuning.heatGlow);
        ImGui::SetNextItemWidth(200.0f);
        tuningChanged |= ImGui::SliderFloat("Intensidade de iluminacao", &tuning.lightStrength,
                                            0.35f, 1.65f, "%.2fx");
        ImGui::SetNextItemWidth(200.f);
        if (ImGui::SliderFloat("Vento e raios pixel", &preferences.sandboxEffectsIntensity, 0.f,
                               1.f, "%.2fx"))
          preferences.save();
        tooltip("Intensidade visual 0-1x; padrão 1x. Não altera a física ou a carga elétrica.");
        bool syncChanged = ImGui::Checkbox("Sincronizacao vertical", &tuning.verticalSync);
        ImGui::SetNextItemWidth(200.0f);
        bool limitChanged = ImGui::SliderInt("Limite de FPS", &tuning.fpsLimit, 30, 144);
        if (syncChanged || limitChanged) {
          tuningChanged = true;
          window.setVerticalSyncEnabled(tuning.verticalSync);
          window.setFramerateLimit(tuning.verticalSync ? 0u
                                                       : static_cast<unsigned>(tuning.fpsLimit));
        }
        ImGui::TextDisabled("Pixels nitidos: filtro nearest-neighbor mantido.");
        ImGui::TextDisabled("Render: %.1f ms/quadro | %.0f FPS", graphicsMs, fps);
      }
      if (tuningChanged) {
        tuning.sanitize();
        world.setGravityScale(tuning.gravity);
        world.setRenderTuning(tuning.heatGlow, tuning.lightStrength);
        preferences.save();
      }
      ImGui::Separator();
      if (pixelButton("RESTAURAR PADROES", ImVec2(195.0f, 33.0f))) {
        preferences.tuning = SimulationTuning{};
        world.setGravityScale(tuning.gravity);
        world.setRenderTuning(tuning.heatGlow, tuning.lightStrength);
        window.setVerticalSyncEnabled(tuning.verticalSync);
        window.setFramerateLimit(static_cast<unsigned>(tuning.fpsLimit));
        preferences.save();
      }
      ImGui::SameLine();
      if (pixelButton("FECHAR", ImVec2(110.0f, 33.0f)))
        showSettings = false;
      ImGui::End();
    }

    const sf::Vector2i pointer =
        laboratoryUiCheck ? uiCheckPointer : sf::Mouse::getPosition(window);
    if (dragging) {
      if (tool != 17 || screen != GameScreen::Playing || !window.hasFocus() ||
          !sf::Mouse::isButtonPressed(sf::Mouse::Left) || ImGui::GetIO().WantCaptureMouse ||
          blocksCanvas(pointer)) {
        world.endDrag();
        dragging = false;
      } else {
        const auto origin = originFor(size, panel, zoom, pan, world);
        const float scale = scaleFor(size, panel, zoom, world);
        world.dragTo((pointer.x - origin.x) / scale - .5f, (pointer.y - origin.y) / scale - .5f,
                     forceIntensity);
      }
    }
    const bool continuousAim =
        aimFiring && aiming && !placeEmitterMode && (continuousFire || tool == 13) &&
        sf::Mouse::isButtonPressed(sf::Mouse::Left) &&
        sf::Mouse::isButtonPressed(sf::Mouse::Right) && !ImGui::GetIO().WantCaptureMouse;
    bool continuousForce = false;
    sf::Vector2i forcePoint;
    bool humanOverlayVisible = false;
    if (showPanel && screen == GameScreen::Playing &&
        (tool == 7 || tool == 30 || temporaryHand || dragging)) {
      const bool onCanvas =
          !blocksCanvas(pointer) && overCanvas(pointer, size, panel, zoom, pan, world);
      if (onCanvas) {
        const auto cell = worldAt(pointer, size, panel, zoom, pan, world);
        const auto p = world.getParticle(cell.x, cell.y);
        if (p.assemblyId)
          inspectedHuman = p.assemblyId;
      }
      if (const auto *human = world.getAnatomy().view(inspectedHuman)) {
        HumanOverlay::Model model;
        model.id = human->state.assemblyId;
        model.blood = human->state.blood;
        model.pain = human->state.pain;
        model.oxygen = human->state.oxygen;
        model.shock = human->state.shock;
        model.cold = human->state.cold;
        model.strength = human->vitality;
        model.energyJ = human->state.chemicalEnergyJ;
        model.flags = human->flags;
        model.alive = human->vitality > .001f;
        model.conscious = (human->flags & HumanFlags::Unconscious) == 0;
        model.supported = human->supported;
        for (std::size_t i = 0; i < model.regions.size(); ++i) {
          const auto &part = human->parts[i];
          auto &region = model.regions[i];
          region.present = part.present;
          region.connected = part.connected;
          region.health = part.health;
          region.strength = part.strength;
          region.cold = (part.flags & HumanFlags::Frozen) ? 1.f : 0.f;
          region.shock = (part.flags & HumanFlags::Shock) ? 1.f : 0.f;
        }
        const float ui = preferences.uiScale;
        const auto bar =
            LaboratoryHud::hotbarBounds(ImVec2(float(size.x), float(size.y)), hudState());
        const float left = preferences.showMaterials ? sideBounds(false).max.x + 8 : 8.f;
        const float right =
            preferences.showEnvironment ? sideBounds(true).min.x - 8 : float(size.x) - 8;
        const float top = sideBounds(false).min.y;
        const float width = std::min(282 * ui, float(size.x) - 16),
                    height = std::min(260 * ui, std::max(140.f, bar.min.y - top - 8));
        const bool fitsBetweenPanels = width <= right - left;
        const float minX = fitsBetweenPanels ? left : 8.f,
                    maxX = fitsBetweenPanels ? right - width : float(size.x) - width - 8;
        const float x =
            std::clamp(pointer.x + 18 + width < right ? pointer.x + 18.f : pointer.x - width - 18.f,
                       minX, std::max(minX, maxX));
        const float y =
            std::clamp(pointer.y - height * .5f, top, std::max(top, bar.min.y - height - 8));
        ImGui::SetNextWindowPos({x, y}, ImGuiCond_Always);
        ImGui::SetNextWindowSize({width, height}, ImGuiCond_Always);
        ImGui::Begin("Condição##humano", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
        pixelWindow();
        ImGui::SetWindowFontScale(ui);
        if (humanUseCheck && uiCheckFrame >= 113 && uiCheckFrame <= 123)
          uiHumanLayout = uiHumanLayout && ImGui::GetContentRegionAvail().x >= 251 * ui && x >= 0 &&
                          y >= 0 && x + width <= size.x && y + height <= size.y;
        HumanOverlay::content(model, ui);
        ImGui::End();
        humanOverlayVisible = true;
        if (humanUseCheck && uiCheckFrame >= 113)
          uiHumanInspect = true;
      }
    }
    if (!humanOverlayVisible && showPanel && screen == GameScreen::Playing && tool == 7 &&
        window.hasFocus() && !ImGui::GetIO().WantCaptureMouse && !blocksCanvas(pointer) &&
        overCanvas(pointer, size, panel, zoom, pan, world)) {
      const auto cell = worldAt(pointer, size, panel, zoom, pan, world);
      const int inspected = world.getParticle(cell.x, cell.y).matId;
      const auto inspectedCell = world.getParticle(cell.x, cell.y);
      const float inspectorHeight = inspectedCell.secondaryMatId > 0 ? 326.f : 283.f;
      const float inspectorX =
          std::min(static_cast<float>(pointer.x + 22), std::max(8.0f, size.x - 256.0f));
      const float inspectorY = std::min(static_cast<float>(pointer.y + 18),
                                        std::max(8.0f, size.y - inspectorHeight - 12));
      ImGui::SetNextWindowPos(ImVec2(inspectorX, inspectorY), ImGuiCond_Always);
      ImGui::SetNextWindowSize(ImVec2(244, inspectorHeight), ImGuiCond_Always);
      ImGui::Begin("Lupa##particula", nullptr,
                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar);
      pixelWindow();
      ImGui::TextColored(ImVec4(0.63f, 0.95f, 0.78f, 1), "%s",
                         inspected ? materialLabel(inspected) : "Espaco vazio");
      ImGui::TextDisabled("Posicao %d : %d", cell.x, cell.y);
      ImGui::Separator();
      const auto tunit = static_cast<Units::Temperature>(preferences.temperatureUnit);
      const auto punit = static_cast<Units::Pressure>(preferences.pressureUnit);
      const auto vunit = static_cast<Units::Speed>(preferences.speedUnit);
      ImGui::Text("Temperatura  %.1f %s",
                  Units::temperature(world.getTemperature(cell.x, cell.y), tunit),
                  Units::temperatureName(tunit));
      ImGui::Text("Umidade      %.0f%%", Units::humidityPercent(world.getHumidity(cell.x, cell.y)));

      ImGui::Text("Pressao      %.2f %s", Units::pressure(world.getPressure(cell.x, cell.y), punit),
                  Units::pressureName(punit));
      if (inspectedCell.secondaryMatId > 0) {
        ImGui::Text("%s %.1f%%", materialLabel(inspectedCell.matId),
                    (1 - inspectedCell.secondaryFraction) * 100);
        ImGui::Text("%s %.1f%%", materialLabel(inspectedCell.secondaryMatId),
                    inspectedCell.secondaryFraction * 100);
      }
      ImGui::Text("Vel. X/Y %.1f/%.1f %s", Units::velocity(inspectedCell.velocityX, vunit),
                  Units::velocity(inspectedCell.velocityY, vunit), Units::speedName(vunit));
      const auto localWind = world.getWindField().sample(float(cell.x), float(cell.y));
      ImGui::Text("Vento X/Y %.1f/%.1f m/s", localWind.x, localWind.y);
      ImGui::Text("Potencial %.1f V", world.getElectricity().potential(inspectedCell));
      ImGui::Text("Carga %.3g C | %.3g S/m", double(inspectedCell.electricCharge),
                  world.getElectricity().conductivity(inspectedCell));
      if (inspectedCell.assemblyId)
        ImGui::Text("Boneco %u | parte %u | %s", unsigned(inspectedCell.assemblyId),
                    unsigned(inspectedCell.partId), inspectedCell.tissue == 2 ? "Osso" : "Tecido");
      ImGui::Text("Dano %.0f%% %s", std::clamp(inspectedCell.damage * 50.0f, 0.0f, 100.0f),
                  inspectedCell.anchored ? "| FIXADO" : "");
      ImGui::End();
    }
    const bool pressed =
        sf::Mouse::isButtonPressed(sf::Mouse::Left) || sf::Mouse::isButtonPressed(sf::Mouse::Right);
    if (screen == GameScreen::Playing && stroking && pressed && !picking && tool != 7 &&
        window.hasFocus() && !ImGui::GetIO().WantCaptureMouse && !blocksCanvas(pointer) &&
        overCanvas(pointer, size, panel, zoom, pan, world)) {
      const auto current = worldAt(pointer, size, panel, zoom, pan, world);
      const int paintId = sf::Mouse::isButtonPressed(sf::Mouse::Right) ? 0 : brush;
      const int appliedTool = sf::Mouse::isButtonPressed(sf::Mouse::Right) ? 0 : tool;
      if (appliedTool == 26) {
        continuousForce = true;
        forcePoint = current;
        forceApplied = true;
      } else if (appliedTool >= FIRST_FORCE_TOOL && appliedTool <= LAST_FORCE_TOOL) {
        const bool heldForce = (appliedTool == 10 || appliedTool == 11 || appliedTool == 13) &&
                               (continuousFire || appliedTool == 13);
        if (heldForce) {
          continuousForce = true;
          forcePoint = current;
        }
        const bool oneShot = appliedTool >= 15 || !continuousFire;
        const std::uint64_t interval = appliedTool == 14   ? 30
                                       : appliedTool == 9  ? 12
                                       : appliedTool == 12 ? 2
                                                           : 1;
        if (!heldForce &&
            (!forceApplied || (!oneShot && world.getSimulationSteps() >= nextStrokeStep))) {
          nextStrokeStep = world.getSimulationSteps() + interval;
          const float radians = forceAngle * 3.14159265f / 180.0f;
          const float fx = std::cos(radians), fy = -std::sin(radians);
          const float forceRadius = std::min(96.0f, radius * 1.9f + 2.0f);
          const auto mode = static_cast<World::ForceMode>(appliedTool - FIRST_FORCE_TOOL);
          const int affected =
              appliedTool == 9
                  ? world.launchObject(current.x, current.y, brush > 0 ? brush : db.getId("Stone"),
                                       radius, fx, fy, forceIntensity)
                  : world.applyForce(current.x, current.y, forceRadius, forceIntensity, mode, fx,
                                     fy, brush, true);
          if (affected > 0)
            status = std::string("Ferramenta aplicada: ") + std::to_string(affected) + " celulas";
          if (affected > 0 && (appliedTool == 9 || appliedTool == 12 || appliedTool == 14))
            audio.play(appliedTool == 14 ? 2 : appliedTool == 12 ? 1 : 0);
          forceApplied = true;
        }
      } else {
        paintStroke(world, previous.x < 0 ? current : previous, current, radius, paintId,
                    appliedTool, thermalIntensity);
      }
      previous = current;
    } else {
      previous = sf::Vector2i(-1, -1);
    }

    if (!window.isOpen())
      break;

    auto applyInteractiveForces = [&] {
      if (physicsBenchmark && benchmarkScene == 12) {
        if (world.getSimulationSteps() % 12 == 0)
          world.fireWeapon(20, float(world.getHeight() - 45), 1, 0,
                           ProjectileSystem::Weapon::Rifle);
        return;
      }
      if (tool == 29 && weaponEquipped) {
        if (!world.isDragging() || weaponActiveKind != sandboxSettings.weaponKind) {
          weaponEquipped = false;
          weaponFiring = false;
        } else {
          const auto aim = worldAt(pointer, size, panel, zoom, pan, world);
          if (std::hypot(aim.x - weaponGripWorld.x, aim.y - weaponGripWorld.y) > .5f)
            weaponAngle = std::atan2(aim.y - weaponGripWorld.y, aim.x - weaponGripWorld.x);
          world.dragTo(weaponGripWorld.x, weaponGripWorld.y, 100);
          if (!world.aimWeapon(weaponGripWorld.x, weaponGripWorld.y, weaponAngle)) {
            weaponEquipped = false;
            weaponFiring = false;
          } else if (weaponFiring && !blocksCanvas(pointer) && !ImGui::GetIO().WantCaptureMouse) {
            const RigidBodySystem::BodyState *held = nullptr;
            const auto &rigid = world.getRigidBodies();
            for (std::size_t index = 0; index < rigid.bodyCount(); ++index)
              if (rigid.body(index).id == weaponBodyId) {
                held = &rigid.body(index);
                break;
              }
            if (held) {
              const float c = std::cos(held->angle), s = std::sin(held->angle);
              const auto local = weaponGripLocal + muzzleLocal;
              world.fireWeapon(held->x + c * local.x - s * local.y,
                               held->y + s * local.x + c * local.y, c, s,
                               static_cast<ProjectileSystem::Weapon>(sandboxSettings.weaponKind));
            } else {
              world.endDrag();
              weaponEquipped = false;
              weaponFiring = false;
            }
          }
        }
      }

      if (continuousForce) {
        const float radians = forceAngle * 3.14159265f / 180.f;
        if (tool == 26)
          world.applyLoad(forcePoint.x, forcePoint.y, float(radius), forceIntensity * 1000.f,
                          std::cos(radians), -std::sin(radians));
        else
          world.applyForce(forcePoint.x, forcePoint.y, std::min(96.f, radius * 1.9f + 2.f),
                           forceIntensity, static_cast<World::ForceMode>(tool - FIRST_FORCE_TOOL),
                           std::cos(radians), -std::sin(radians), brush, true);
      }
      if (continuousAim) {
        const bool force = tool == 10 || tool == 11 || tool == 13;
        if (force || world.getSimulationSteps() >= nextAimStep) {
          fireAim();
          nextAimStep = world.getSimulationSteps() + (tool == 14 ? 30 : tool == 9 ? 12 : 2);
        }
      }
    };
    double benchmarkEditMs = 0;
    if ((physicsBenchmark && benchmarkScene == 3 && !benchmarkFractured &&
         (benchmarkRealTime ? world.getSimulationSteps() >= 30 : benchmarkFrame == 30)) ||
        (physicsCheck && physicsScene == 3 && world.getSimulationSteps() == 30)) {
      const auto editStart = ProfileClock::now();
      fragmentNativeBenchmark(world);
      benchmarkFractured = true;
      benchmarkEditMs = profileMilliseconds(editStart, ProfileClock::now());
    }
    if ((!physicsBenchmark || benchmarkRealTime) && !paused && screen == GameScreen::Playing)
      pacer.push(frame.asSeconds(), preferences.tuning);
    const auto simulationStart = std::chrono::steady_clock::now();
    const auto physicalStepsBefore = world.getSimulationSteps();
    int stepsThisFrame = 0;
    while ((!physicsBenchmark || benchmarkRealTime) && !paused && screen == GameScreen::Playing &&
           pacer.readyCanonical(preferences.tuning) &&
           stepsThisFrame < preferences.tuning.maxUpdatesPerFrame &&
           (stepsThisFrame == 0 || std::chrono::duration<float, std::milli>(
                                       std::chrono::steady_clock::now() - simulationStart)
                                           .count() < preferences.tuning.frameBudgetMs)) {
      applyInteractiveForces();
      world.advanceFixedStep();
      pacer.consumeCanonical();
      ++stepsThisFrame;
    }
    if (stepOnce || physicsCheck || (physicsBenchmark && !benchmarkRealTime)) {
      applyInteractiveForces();
      world.advanceFixedStep();
      stepOnce = false;
    }
    const auto benchmarkSimulationEnd =
        physicsBenchmark ? ProfileClock::now() : ProfileClock::time_point{};
    physicalAudio.setEnabled(audio.enabled && !physicsBenchmark);
    physicalAudio.setVolume(audio.volume);
    const auto listeningCell =
        worldAt({int(size.x / 2), int(size.y / 2)}, size, panel, zoom, pan, world);
    physicalAudio.setListener(float(listeningCell.x), float(listeningCell.y),
                              std::max(size.x, size.y) /
                                  std::max(.1f, scaleFor(size, panel, zoom, world)) * .5f);
    physicalAudio.update(world, dt, paused || screen != GameScreen::Playing);
    if (preferences.soundEnabled != audio.enabled || preferences.soundVolume != audio.volume) {
      preferences.soundEnabled = audio.enabled;
      preferences.soundVolume = audio.volume;
      if (!laboratoryUiCheck && !physicsCheck && !physicsBenchmark)
        preferences.save();
    }
    if (frame.asSeconds() > 0.0001f)
      effectiveTicksPerSecond =
          effectiveTicksPerSecond * 0.9f +
          ((world.getSimulationSteps() - physicalStepsBefore) / frame.asSeconds()) * 0.1f;
    simulationMs = simulationMs * 0.9f + std::chrono::duration<float, std::milli>(
                                             std::chrono::steady_clock::now() - simulationStart)
                                                 .count() *
                                             0.1f;
    statsTimer += dt;
    if (statsTimer > 0.5f) {
      stats = world.getStats();
      statsTimer = 0.0f;
    }

    const float scale = scaleFor(size, panel, zoom, world);
    const auto origin = originFor(size, panel, zoom, pan, world);
    world.setScale(scale, scale);
    world.setPosition(origin.x, origin.y);
    window.clear(sf::Color(12, 15, 19));
    const auto graphicsStart = std::chrono::steady_clock::now();
    world.render(window);
    sandboxEffects.draw(window, world.getParticles(), world.getWidth(), world.getHeight(),
                        world.getWindField(), world.getElectricity(), origin, scale,
                        world.elapsedTime, preferences.sandboxEffectsIntensity, tool == 7,
                        &world.getRigidBodies().connectionViews(), &world.getProjectileSystem());
    previewVertices.clear();
    for (const auto &projectile : world.getProjectileSystem().projectiles()) {
      const sf::Vector2f a(origin.x + projectile.previousX * scale,
                           origin.y + projectile.previousY * scale),
          b(origin.x + projectile.x * scale, origin.y + projectile.y * scale);
      const float length = std::hypot(b.x - a.x, b.y - a.y);
      const float nx = length > 0 ? -(b.y - a.y) / length : 0,
                  ny = length > 0 ? (b.x - a.x) / length : 1;
      const float thickness = std::max(1.f, std::floor(scale * .35f));
      for (auto point : {sf::Vector2f(a.x + nx * thickness, a.y + ny * thickness),
                         sf::Vector2f(b.x + nx * thickness, b.y + ny * thickness),
                         sf::Vector2f(b.x - nx * thickness, b.y - ny * thickness),
                         sf::Vector2f(a.x - nx * thickness, a.y - ny * thickness)})
        previewVertices.emplace_back(point, sf::Color(255, 222, 154, 210));
    }
    if (!previewVertices.empty())
      window.draw(previewVertices.data(), previewVertices.size(), sf::Quads);
    if (humanUseCheck)
      uiMuzzle = uiMuzzle || sandboxEffects.stats().muzzleFlashes > 0;
    const auto benchmarkRenderEnd =
        physicsBenchmark ? ProfileClock::now() : ProfileClock::time_point{};
    graphicsMs = graphicsMs * 0.9f + std::chrono::duration<float, std::milli>(
                                         std::chrono::steady_clock::now() - graphicsStart)
                                             .count() *
                                         0.1f;
    const bool canvasHover = screen == GameScreen::Playing &&
                             (window.hasFocus() || laboratoryUiCheck) &&
                             !ImGui::GetIO().WantCaptureMouse && !blocksCanvas(pointer) &&
                             overCanvas(pointer, size, panel, zoom, pan, world);
    if (buildGesture && (tool < 18 || tool == 24)) {
      const std::array<int, 8> key = {buildStart.x, buildStart.y,     buildEnd.x, buildEnd.y,
                                      buildShape,   int(buildFilled), radius,     tool};
      if (key != previewKey) {
        buildPreview =
            tool == 24 ? SandboxObjects::cut(buildStart, buildEnd, radius)
                       : Construction::shapeCells(static_cast<Construction::Shape>(buildShape - 1),
                                                  buildStart, buildEnd, buildFilled, radius);
        previewKey = key;
      }
      previewVertices.clear();
      for (const auto point : buildPreview) {
        const auto resident = world.getParticle(point.x, point.y);
        const bool valid = world.inBounds(point.x, point.y) && !resident.anchored &&
                           (tool == 3 || tool == 24 || resident.matId == 0);
        const sf::Color color =
            valid ? sf::Color(110, 235, 188, 110) : sf::Color(255, 104, 112, 140);
        const float x = float(point.x), y = float(point.y);
        for (const auto offset :
             {sf::Vector2f(0, 0), sf::Vector2f(1, 0), sf::Vector2f(1, 1), sf::Vector2f(0, 1)})
          previewVertices.emplace_back(sf::Vector2f(x + offset.x, y + offset.y), color);
      }
      sf::RenderStates state;
      state.transform.translate(origin).scale(scale, scale);
      if (!previewVertices.empty())
        window.draw(previewVertices.data(), previewVertices.size(), sf::Quads, state);
    }
    if ((tool == 19 || tool == 27) && canvasHover) {
      if (tool == 27)
        refreshObjectStamp();
      const auto &placement = tool == 27 ? objectStamp : clipboard;
      if (!placement.empty()) {
        const auto cell = worldAt(pointer, size, panel, zoom, pan, world);
        const Construction::Point position{cell.x - (tool == 27 ? placement.width / 2 : 0),
                                           cell.y - (tool == 27 ? placement.height / 2 : 0)};
        const bool valid = Construction::canPaste(world, placement, position);
        previewVertices.clear();
        for (const auto &part : placement.cells) {
          const float x = float(part.x), y = float(part.y);
          sf::Color color = part.particle.color;
          color.a = 150;
          if (!valid)
            color = sf::Color(255, 100, 115, 150);
          for (const auto offset :
               {sf::Vector2f(0, 0), sf::Vector2f(1, 0), sf::Vector2f(1, 1), sf::Vector2f(0, 1)})
            previewVertices.emplace_back(sf::Vector2f(x + offset.x, y + offset.y), color);
        }
        sf::RenderStates state;
        state.transform.translate(origin)
            .scale(scale, scale)
            .translate(float(position.x), float(position.y));
        window.draw(previewVertices.data(), previewVertices.size(), sf::Quads, state);
      }
    }
    if (tool == 29 && weaponEquipped) {
      const auto center = sf::Vector2f(origin.x + (weaponGripWorld.x + .5f) * scale,
                                       origin.y + (weaponGripWorld.y + .5f) * scale);
      auto *draw = ImGui::GetForegroundDrawList();
      draw->AddRect({center.x - 3, center.y - 3}, {center.x + 3, center.y + 3},
                    IM_COL32(133, 238, 193, 190));
    }
    if (connectionPending && tool == 22) {
      const auto cell = worldAt(pointer, size, panel, zoom, pan, world);
      auto *draw = ImGui::GetForegroundDrawList();
      const ImVec2 a(origin.x + (connectionStart.x + .5f) * scale,
                     origin.y + (connectionStart.y + .5f) * scale);
      const ImVec2 b(origin.x + (cell.x + .5f) * scale, origin.y + (cell.y + .5f) * scale);
      draw->AddLine(a, b, IM_COL32(155, 235, 204, 180), 2);
      draw->AddRect({a.x - 3, a.y - 3}, {a.x + 3, a.y + 3}, IM_COL32(255, 225, 150, 255));
    }
    if ((buildGesture || selectionReady) && tool == 18) {
      ImDrawList *draw = ImGui::GetForegroundDrawList();
      const ImVec2 a(origin.x + std::min(buildStart.x, buildEnd.x) * scale,
                     origin.y + std::min(buildStart.y, buildEnd.y) * scale);
      const ImVec2 b(origin.x + (std::max(buildStart.x, buildEnd.x) + 1) * scale,
                     origin.y + (std::max(buildStart.y, buildEnd.y) + 1) * scale);
      draw->AddRectFilled(a, b, IM_COL32(139, 206, 255, 24));
      draw->AddRect(a, b, IM_COL32(177, 226, 255, 255), 0, 0, 2);
    }
    if (canvasHover && (tool == 17 || tool == 15 || tool == 16)) {
      const auto cell = worldAt(pointer, size, panel, zoom, pan, world);
      const auto *body = world.getRigidBodies().bodyAt(world.getIndex(cell.x, cell.y));
      if (body) {
        previewVertices.clear();
        const float c = std::cos(body->angle), s = std::sin(body->angle);
        const sf::Color color =
            body->anchored ? sf::Color(255, 207, 119, 210) : sf::Color(129, 238, 196, 210);
        auto edge = [&](float x, float y, float dx, float dy) {
          for (auto point : {sf::Vector2f(x, y), sf::Vector2f(x + dx, y + dy)})
            previewVertices.emplace_back(sf::Vector2f(body->x + .5f + c * point.x - s * point.y,
                                                      body->y + .5f + s * point.x + c * point.y),
                                         color);
        };
        for (const auto &part : body->cells) {
          if (part.exposedEdges & 1)
            edge(part.localX - .5f, part.localY - .5f, 0, 1);
          if (part.exposedEdges & 2)
            edge(part.localX + .5f, part.localY - .5f, 0, 1);
          if (part.exposedEdges & 4)
            edge(part.localX - .5f, part.localY - .5f, 1, 0);
          if (part.exposedEdges & 8)
            edge(part.localX - .5f, part.localY + .5f, 1, 0);
        }
        sf::RenderStates state;
        state.transform.translate(origin).scale(scale, scale);
        if (!previewVertices.empty())
          window.draw(previewVertices.data(), previewVertices.size(), sf::Lines, state);
      }
    }
    window.setMouseCursorVisible(!canvasHover);
    if (canvasHover) {
      auto *draw = ImGui::GetForegroundDrawList();
      const ImVec2 p(float(pointer.x), float(pointer.y));
      draw->AddRectFilled(ImVec2(p.x - 1, p.y - 5), ImVec2(p.x + 1, p.y + 5),
                          IM_COL32(230, 255, 246, 240));
      draw->AddRectFilled(ImVec2(p.x - 5, p.y - 1), ImVec2(p.x + 5, p.y + 1),
                          IM_COL32(230, 255, 246, 240));
      if (tool != 18 && tool != 19)
        PixelIcons::drawTool(draw, ImVec2(p.x + 8, p.y + 8), 16, tool,
                             IM_COL32(255, 219, 146, 255));
      else
        LaboratoryHud::constructionIcon(draw, ImVec2(p.x + 8, p.y + 8), 16, tool);
    }
    if (overCanvas(pointer, size, panel, zoom, pan, world) && window.hasFocus() &&
        !ImGui::GetIO().WantCaptureMouse && !blocksCanvas(pointer)) {
      const float r = static_cast<float>(radius) * scale;
      sf::CircleShape preview(std::max(r, 1.0f));
      preview.setOrigin(preview.getRadius(), preview.getRadius());
      preview.setPosition(
          origin.x + (worldAt(pointer, size, panel, zoom, pan, world).x + 0.5f) * scale,
          origin.y + (worldAt(pointer, size, panel, zoom, pan, world).y + 0.5f) * scale);
      preview.setFillColor(tool == 1   ? sf::Color(255, 105, 60, 38)
                           : tool == 2 ? sf::Color(95, 174, 255, 38)
                                       : sf::Color(80, 225, 160, 35));
      preview.setOutlineColor(tool == 1   ? sf::Color(255, 146, 84, 210)
                              : tool == 2 ? sf::Color(120, 202, 255, 210)
                                          : sf::Color(110, 245, 185, 190));
      preview.setOutlineThickness(1.0f);
      window.draw(preview);
    }
    if (aiming && screen == GameScreen::Playing) {
      const float dx = static_cast<float>(aimAnchorScreen.x - aimCursorScreen.x);
      const float dy = static_cast<float>(aimAnchorScreen.y - aimCursorScreen.y);
      const float drag = std::sqrt(dx * dx + dy * dy);
      const float radians = forceAngle * 3.14159265f / 180.0f;
      const float ux = drag < 5.0f ? std::cos(radians) : dx / drag;
      const float uy = drag < 5.0f ? -std::sin(radians) : dy / drag;
      const float power = std::clamp(forceIntensity, 1.f, 100.f);
      const float length = (tool == 13 || tool == 14) ? 0.f : std::min(550.f, 46.f + power * 8.f);
      ImDrawList *draw = ImGui::GetForegroundDrawList();
      const ImVec2 anchor(static_cast<float>(aimAnchorScreen.x),
                          static_cast<float>(aimAnchorScreen.y));
      const ImVec2 cursor(static_cast<float>(aimCursorScreen.x),
                          static_cast<float>(aimCursorScreen.y));
      const ImU32 aimColor = IM_COL32(255, 220, 126, 255);
      draw->AddLine(anchor, cursor, IM_COL32(225, 154, 112, 190), 2.0f);
      draw->AddCircle(anchor, 8.0f, aimColor, 12, 2.0f);
      draw->AddLine(ImVec2(anchor.x - 11, anchor.y), ImVec2(anchor.x + 11, anchor.y), aimColor,
                    1.0f);
      draw->AddLine(ImVec2(anchor.x, anchor.y - 11), ImVec2(anchor.x, anchor.y + 11), aimColor,
                    1.0f);
      ImVec2 previousDot = anchor;
      for (int sample = 1; sample <= 20; ++sample) {
        const float fraction = static_cast<float>(sample) / 20.0f;
        const float distance = length * fraction;
        const float gravityOffset =
            (tool == 9 || tool == 12) ? fraction * fraction * 35.0f / std::max(power, 0.5f) : 0.0f;
        const ImVec2 dot(anchor.x + ux * distance, anchor.y + uy * distance + gravityOffset);
        if (sample % 2 == 0)
          draw->AddLine(previousDot, dot, aimColor, 2.0f);
        previousDot = dot;
      }
      const ImVec2 destination(
          anchor.x + ux * length,
          anchor.y + uy * length +
              ((tool == 9 || tool == 12) ? 35.0f / std::max(power, 0.5f) : 0.0f));
      draw->AddCircleFilled(destination, 4.0f, aimColor);
      ImGui::SetNextWindowPos(
          ImVec2(std::clamp(anchor.x + 20.0f, 6.0f, static_cast<float>(size.x) - 205.0f),
                 std::clamp(anchor.y - 67.0f, 6.0f, static_cast<float>(size.y) - 72.0f)),
          ImGuiCond_Always);
      ImGui::SetNextWindowSize(ImVec2(194.0f, 57.0f), ImGuiCond_Always);
      ImGui::Begin("Mira##pixel", nullptr,
                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar);
      pixelWindow();
      ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.50f, 1.0f), "MIRA ATIVA");
      ImGui::TextDisabled("Forca %.1f / 100  |  Esquerdo: disparar", power);
      ImGui::End();
    }
    const auto benchmarkImguiStart =
        physicsBenchmark ? ProfileClock::now() : ProfileClock::time_point{};
    ImGui::SFML::Render(window);
    const auto benchmarkImguiEnd =
        physicsBenchmark ? ProfileClock::now() : ProfileClock::time_point{};
    if (physicsCheck &&
        (world.getSimulationSteps() == 1 || world.getSimulationSteps() == 30 ||
         (physicsScene >= 8 &&
          (world.getSimulationSteps() == 60 || world.getSimulationSteps() == 90)) ||
         world.getSimulationSteps() == 120 || world.getSimulationSteps() == physicsCheckSteps)) {
      sf::Texture capture;
      if (!capture.create(window.getSize().x, window.getSize().y))
        return 3;
      capture.update(window);
      const std::string name = "physics-scene-" + std::to_string(physicsScene) + "-step-" +
                               std::to_string(world.getSimulationSteps()) + ".png";
      if (!capture.copyToImage().saveToFile(name))
        return 3;
    }
    if (laboratoryUiCheck) {
      std::string image;
      if (uiCheckFrame == 7)
        image = "laboratory-ui-1280x720.png";
      if (uiCheckFrame == 12)
        image = "laboratory-ui-1920x1080.png";
      if (uiCheckFrame == 17)
        image = "laboratory-ui-960x640.png";
      if (uiCheckFrame == 23)
        image = "build-tests/ui-hotbar-click.png";
      if (uiCheckFrame == 26)
        image = "build-tests/ui-material-click.png";
      if (uiCheckFrame == 20)
        image = "laboratory-ui-menu.png";
      if (uiCheckFrame == 32)
        image = "pixel-ui-fluids.png";
      if (uiCheckFrame == 52)
        image = "workbench-ui-125.png";
      if (uiCheckFrame == 55)
        image = "workbench-ui-150.png";
      if (uiCheckFrame == 60)
        image = "workbench-ui-favorites.png";
      if (uiCheckFrame == 35)
        image = "workbench-shape-preview.png";
      if (uiCheckFrame == 63)
        image = "workbench-ui-framed.png";
      if (humanUseCheck && uiCheckFrame == 87)
        image = "build-tests/human-muzzle.png";
      if (humanUseCheck && uiCheckFrame == 116)
        image = "build-tests/human-inspect-1280.png";
      if (humanUseCheck && uiCheckFrame == 118)
        image = "build-tests/human-inspect-1920.png";
      if (humanUseCheck && uiCheckFrame == 120)
        image = "build-tests/human-inspect-960.png";
      if (humanUseCheck && uiCheckFrame == 122)
        image = "build-tests/human-inspect-150.png";
      if (humanUseCheck && uiCheckFrame == 131)
        image = "build-tests/human-standing.png";
      if (humanUseCheck && uiCheckFrame == 133)
        image = "build-tests/human-limb-loss.png";
      if (objectsUiCheck && uiCheckFrame == 66)
        image = "build-tests/objects-catalog.png";
      if (objectsUiCheck && uiCheckFrame == 76)
        image = "build-tests/objects-human-preview.png";
      if (objectsUiCheck && uiCheckFrame == 90)
        image = "build-tests/objects-weapon.png";
      if (objectsUiCheck && uiCheckFrame == 96)
        image = "build-tests/objects-electricity.png";
      if (objectsUiCheck && uiCheckFrame == 98)
        image = "build-tests/objects-1920.png";
      if (objectsUiCheck && uiCheckFrame == 101)
        image = "build-tests/objects-960.png";
      if (settingsUiCheck && uiCheckFrame == 68)
        image = "build-evidence/settings-1280.png";
      if (settingsUiCheck && uiCheckFrame == 72)
        image = "build-evidence/settings-1920.png";
      if (settingsUiCheck && uiCheckFrame == 76)
        image = "build-evidence/settings-960.png";
      if (!image.empty()) {
        sf::Texture result;
        if (!result.create(size.x, size.y))
          return 3;
        result.update(window);
        if (!result.copyToImage().saveToFile(image))
          return 3;
      }
    }
    const auto benchmarkDisplayStart =
        physicsBenchmark ? ProfileClock::now() : ProfileClock::time_point{};
    window.display();
    if (laboratoryUiCheck) {
      if (uiCheckFrame == 8) {
        window.setSize({1920, 1080});
        window.setView(sf::View(sf::FloatRect(0, 0, 1920, 1080)));
      }
      if (uiCheckFrame == 13) {
        window.setSize({960, 640});
        window.setView(sf::View(sf::FloatRect(0, 0, 960, 640)));
      }
      if (uiCheckFrame == 18)
        screen = GameScreen::PauseMenu;
      if (settingsUiCheck && uiCheckFrame == 65) {
        showSettings = true;
        window.setSize({1280, 720});
        window.setView(sf::View(sf::FloatRect(0, 0, 1280, 720)));
      }
      if (settingsUiCheck && uiCheckFrame == 69) {
        window.setSize({1920, 1080});
        window.setView(sf::View(sf::FloatRect(0, 0, 1920, 1080)));
      }
      if (settingsUiCheck && uiCheckFrame == 73) {
        window.setSize({960, 640});
        window.setView(sf::View(sf::FloatRect(0, 0, 960, 640)));
      }
      if (++uiCheckFrame > (humanUseCheck ? 134 : objectsUiCheck ? 102 : settingsUiCheck ? 77 : 64))
        window.close();
    }
    if (physicsBenchmark) {
      const auto benchmarkEnd = ProfileClock::now();
      if (!benchmarkRealTime && world.getSimulationSteps() - physicalStepsBefore != 1) {
        ImGui::SFML::Shutdown();
        return 5;
      }
      if (benchmarkRealTime ? physicalStepsBefore >= 30 : benchmarkFrame >= 30) {
        const double inputUi = profileMilliseconds(benchmarkStart, simulationStart) -
                               benchmarkEditMs - audio.submissionMs +
                               profileMilliseconds(benchmarkSimulationEnd, graphicsStart) +
                               profileMilliseconds(benchmarkRenderEnd, benchmarkImguiStart);
        writeNativeProfile(
            benchmarkCsv, world, benchmarkScene, benchmarkRows++,
            world.getSimulationSteps() - physicalStepsBefore, std::max(0.0, inputUi),
            benchmarkEditMs, profileMilliseconds(simulationStart, benchmarkSimulationEnd),
            profileMilliseconds(graphicsStart, benchmarkRenderEnd),
            profileMilliseconds(benchmarkImguiStart, benchmarkImguiEnd),
            profileMilliseconds(benchmarkDisplayStart, benchmarkEnd), audio.submissionMs,
            profileMilliseconds(benchmarkStart, benchmarkEnd), pacer.debt, benchmarkRealTime);
      }
      ++benchmarkFrame;
      if (benchmarkRealTime
              ? world.getSimulationSteps() >= static_cast<std::uint64_t>(30 + benchmarkSamples)
              : benchmarkFrame >= 30 + benchmarkSamples)
        window.close();
    }
    if (physicsCheck && world.getSimulationSteps() % 60 == 0)
      std::cout << "step=" << world.getSimulationSteps()
                << " bodies=" << world.getRigidBodies().bodyCount()
                << " liquid_substeps=" << world.getLiquidSolver().stats().substeps
                << " raster_constraints=" << world.getRigidBodies().stats().rasterConstraints
                << std::endl;
    if (physicsCheck && world.getSimulationSteps() == physicsCheckSteps)
      window.close();
  }
  world.endDrag();
  ImGui::SFML::Shutdown();
  if (humanUseCheck) {
    std::cout << "Human use heal=" << uiHeal << " hand=" << uiHand
              << " inspection=" << uiHumanInspect << " layout=" << uiHumanLayout
              << " muzzle=" << uiMuzzle << " standing=" << uiStanding << " limb_loss=" << uiLimbLoss
              << '\n';
    if (!uiHeal || !uiHand || !uiHumanInspect || !uiHumanLayout || !uiMuzzle || !uiStanding ||
        !uiLimbLoss)
      return 5;
  }
  if (objectsUiCheck) {
    std::cout << "Objects UI place=" << uiObjectPlaced << " undo=" << uiObjectUndo
              << " human=" << uiHuman << " weapon=" << uiWeapon << " fire=" << uiShot << '\n';
    if (!uiObjectPlaced || !uiObjectUndo || !uiHuman || !uiWeapon || !uiShot)
      return 5;
  }
  if (laboratoryUiCheck) {
    std::cout << "Laboratory UI: wheel=" << uiCheckPassed << " tool=" << uiToolClick
              << " material=" << uiMaterialClick << " palette=" << uiPaletteWheel
              << " build=" << uiBuild << " undo=" << uiUndo << " redo=" << uiRedo
              << " copy_rotate_paste=" << uiCopy << " favorites=" << uiFavorites
              << " framed=" << uiFramed << " screenshots=10" << '\n';
    return uiCheckPassed && uiToolClick && uiMaterialClick && uiPaletteWheel && uiBuild && uiUndo &&
                   uiRedo && uiCopy && uiFavorites && uiFramed
               ? 0
               : 5;
  }
  return 0;
}
