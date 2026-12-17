#pragma once

#include "Chunk.h"
#include "MaterialDB.h"
#include "Particle.h"
#include "RigidBodySystem.h"
#include "LiquidSolver.h"
#include "SurfaceRenderer.h"
#include "WindField.h"
#include "Electricity.h"
#include "MaterialCuring.h"
#include "Anatomy.h"
#include "ProjectileSystem.h"
#include <SFML/Graphics.hpp>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

struct LiquidMixture;

struct WorldStats {
  double liquidVolumeCells = 0;
  std::size_t particles = 0;
  std::size_t plants = 0;
  std::size_t lifeCells = 0;
  std::uint64_t reactions = 0;
  float daylight = 0.0f;
  float soilMoisture = 0.0f;
  float cloudCover = 0.0f;
  float rainIntensity = 0.0f;
  float stormIntensity = 0.0f;
  bool tornadoActive = false;
  std::size_t movingParticles = 0;
};

class World {
public:
  struct StepTimings {
    double environmentMs = 0, structuresMs = 0, transportMs = 0, fieldsMs = 0;
    double gasMs = 0, liquidMs = 0, cellsMs = 0;
    double windMs = 0, electricMs = 0, curingMs = 0;
    double anatomyMs = 0, projectileMs = 0;
  };
  struct RenderTimings {
    double backgroundMs = 0, surfacesMs = 0, pixelsMs = 0, uploadMs = 0, drawMs = 0, totalMs = 0;
    bool reusedTexture = false;
  };
  const RenderTimings &getRenderTimings() const { return renderTimings; }
  const SurfaceRenderer::EffectsStats &getEffectsStats() const {
    return surfaceRenderer.effectsStats();
  }
  void setDetailedTimingEnabled(bool value) { detailedTimings = value; }
  const StepTimings &getStepTimings() const { return stepTimings; }
  const RigidBodySystem &getRigidBodies() const { return rigidBodies; }
  const LiquidSolver &getLiquidSolver() const { return liquidSolver; }
  void setPressureBackend(std::shared_ptr<PressureSolver::Backend> backend) {
    liquidSolver.setPressureBackend(std::move(backend));
  }
  const Anatomy &getAnatomy() const { return anatomy; }
  const ProjectileSystem &getProjectileSystem() const { return projectileSystem; }
  const WindField &getWindField() const { return windField; }
  const Electricity &getElectricity() const { return electricity; }
  const std::vector<Particle> &getParticles() const { return grid; }
  float getElapsedTime() const { return elapsedTime; }
  enum class RenderMode {
    Normal,
    Temperature,
    Humidity,
    Nutrients,
    Saturation,
    Pressure,
    Stress,
    Velocity
  };
  enum class Biome { Temperate, Arid, Wetland };
  enum class Environment { Natural, Laboratory };
  enum class ForceMode { Launch, Impulse, Fan, Jet, Attraction, Explosion, Anchor, Release };

  struct Emitter {
    int x = 0, y = 0, materialId = 0;
    ForceMode mode = ForceMode::Jet;
    float intensity = 3.0f, radius = 4.0f;
    float directionX = 1.0f, directionY = 0.0f;
  };

  struct Snapshot {
    std::vector<RigidBodySystem::BodyState> rigidBodies;
    std::vector<RigidBodySystem::ConnectionState> connections;
    WindField windField;
    ProjectileSystem::State projectiles;
    std::vector<HumanState> humans;
    std::vector<Particle> grid;
    std::vector<float> temperature, humidity, nutrients;
    std::vector<float> soilWater, atmosphericVapor, atmosphericCloud;
    int width = 0, height = 0;
    int groundLevel = 0;
    float elapsedTime = 0.0f;
    double pendingSimulationSeconds = 0.0;
    std::uint64_t simulationSteps = 0;
    int fieldTickCounter = 0, hydrologyTickCounter = 0, lifeTickCounter = 0;
    int weatherTickCounter = 0, emitterTickCounter = 0;
    float timeOfDay = 0.0f;
    float daylight = 0.7f;
    bool rainEnabled = false;
    bool dayNightEnabled = false;
    Biome biome = Biome::Temperate;
    Environment environment = Environment::Laboratory;
    std::vector<Emitter> emitters;
    std::uint32_t seed = 1;
    std::uint64_t reactions = 0;
    float cloudiness = 0.2f;
    float wind = 0.0f;
    bool automaticWeather = false;
    float stormIntensity = 0.0f;
    int stormTicks = 0;
    float tornadoX = 0.0f;
    int tornadoTicks = 0;
    float climateOffset = 0.0f;
    float dayLengthSeconds = 120.0f;
  };

  World(int width, int height);
  void resize(int width, int height);
  void setParticle(int x, int y, int matId);
  Particle getParticle(int x, int y) const;
  Particle &getParticleRef(int x, int y);
  void clear();
  void createLaboratory(std::uint32_t seed = 1);
  void createPhysicsExperiment(int scenario, std::uint32_t seed = 719);
  void update(float dt);
  void advanceFixedStep();

  static constexpr float fixedTimeStep() { return 1.0f / 60.0f; }
  std::uint64_t getSimulationSteps() const { return simulationSteps; }
  void render(sf::RenderWindow &window);
  bool save(const std::filesystem::path &path) const;
  bool load(const std::filesystem::path &path);
  Snapshot captureSnapshot() const;
  void restoreSnapshot(const Snapshot &snapshot);
  WorldStats getStats() const;

  void setScale(float scaleX, float scaleY);
  void setPosition(float x, float y);
  void setGraphicsQuality(int quality);
  void setRenderTuning(bool glow, float lighting);
  void setGravityScale(float scale);
  float getGravityScale() const { return gravityScale; }
  sf::Vector2f getSpriteScale() const;
  sf::Vector2f getSpritePosition() const;
  int getWidth() const { return width; }
  int getHeight() const { return height; }
  Biome getBiome() const { return biome; }
  Environment getEnvironment() const { return environment; }
  std::uint32_t getSeed() const { return seed; }
  bool inBounds(int x, int y) const;
  int getIndex(int x, int y) const;
  float getTemperature(int x, int y) const;
  float getHumidity(int x, int y) const;
  float getNutrients(int x, int y) const;
  float getSoilSaturation(int x, int y) const;
  float getPressure(int x, int y) const;
  int getGroundLevel() const { return groundLevel; }
  float getRainIntensity() const { return rainIntensity; }
  void changeNutrients(int x, int y, float amount);
  void changeHumidity(int x, int y, float amount);
  void changeTemperature(int x, int y, float amount);
  int applyForce(int x, int y, float radius, float intensity, ForceMode mode,
                 float directionX = 1.0f, float directionY = 0.0f, int selectedMaterial = 0,
                 bool directed = false);
  int emitMaterial(int x, int y, int materialId, int amount, float intensity, float directionX,
                   float directionY);
  int launchObject(float x, float y, int materialId, int radius, float directionX, float directionY,
                   float strength);
  bool beginDrag(float x, float y, float strength);
  void dragTo(float x, float y, float strength);
  void endDrag();
  bool isDragging() const { return rigidBodies.isDragging(); }
  int healHuman(int x, int y, float radius);
  bool spawnHuman(int x, int y, int scale = 1);
  void reloadWeapon(ProjectileSystem::Weapon weapon) { projectileSystem.reload(weapon); }
  bool fireWeapon(float x, float y, float dx, float dy, ProjectileSystem::Weapon weapon);
  bool aimWeapon(float gripX, float gripY, float angle);
  void applyProjectileHit(int x, int y, float energyJ, float impulseXNs, float impulseYNs);
  double electrify(int x, int y, float radius, double volts);
  double discharge(int x, int y, float radius);
  bool connect(RigidBodySystem::ConnectionType type, float ax, float ay, float bx, float by,
               float maxForce, float stiffness = 3, float damping = .7f);
  int disconnectAt(float x, float y, float radius);
  MaterialCuring::MixResult mixConcrete(int x, int y, int radius, float batchKg = 50.f);
  int applyLoad(int x, int y, float radius, float forceNewtons, float dx, float dy);
  bool installEmitter(const Emitter &emitter);
  void clearEmitters();
  std::size_t getEmitterCount() const { return emitters.size(); }
  float getClockHour() const;
  void setClockHour(float hour);
  float dayLengthSeconds = 120.0f;
  float getStormIntensity() const { return stormIntensity; }
  const std::deque<std::string> &getEvents() const { return recentEvents; }
  void consumeSoilWater(int x, int y, float amount);
  void releaseVapor(int x, float amount);

  RenderMode renderMode = RenderMode::Normal;
  bool rainEnabled = false;
  bool dayNightEnabled = false;
  float daylight = 0.7f;
  float elapsedTime = 0.0f;
  float timeOfDay = 0.0f;
  float cloudiness = 0.2f;
  float wind = 0.0f;
  bool automaticWeather = false;
  float climateOffset = 0.0f;

private:
  friend class Anatomy;
  Anatomy anatomy;
  ProjectileSystem projectileSystem;
  float weaponGripX = 0, weaponGripY = 0;
  mutable RigidBodySystem rigidBodies;
  LiquidSolver liquidSolver;
  WindField windField;
  Electricity electricity;
  MaterialCuring materialCuring;
  SurfaceRenderer surfaceRenderer;
  std::vector<unsigned char> surfaceStaticMask;
  std::vector<SurfaceBodyCell> surfaceBodyCells;
  bool surfaceDirty = true;
  std::uint64_t surfaceStep = ~std::uint64_t{0};
  int surfaceQuality = -1;
  float surfaceLight = -1;
  RigidBodySystem::Grid rigidGrid();
  void synchronizeRigidCache() const;
  StepTimings stepTimings;
  RenderTimings renderTimings;
  bool detailedTimings = false;
  std::uint64_t visualRevision = 0, textureRevision = ~std::uint64_t{0},
                textureStep = ~std::uint64_t{0};
  std::array<float, 7> textureStamp{};
  RenderMode textureMode = RenderMode::Normal;
  int textureQuality = -1;
  bool textureGlow = false;
  double pendingSimulationSeconds = 0.0;
  std::uint64_t simulationSteps = 0;
  void stepSimulation();
  int width;
  int height;
  int chunksX;
  int chunksY;
  std::vector<Particle> grid;
  std::vector<Chunk> chunks;
  std::vector<sf::Uint8> pixelData;
  sf::Texture texture;
  sf::Sprite sprite;
  std::vector<float> tempA, tempB;
  std::vector<float> humidA, humidB;
  std::vector<float> nutA, nutB;
  std::vector<float> soilWater, soilWaterNext, pressureField;
  std::vector<float> atmosphericVapor, atmosphericCloud;
  float rainIntensity = 0.0f;
  float stormIntensity = 0.0f;
  int stormTicks = 0;
  float tornadoX = 0.0f;
  int tornadoTicks = 0;
  int groundLevel = 360;
  int hydrologyTickCounter = 0;
  int pressureTickCounter = 0;
  bool usingBufferA = true;
  int fieldTickCounter = 0;
  int lifeTickCounter = 0;
  int weatherTickCounter = 0;
  int structuralTickCounter = 0;
  int structuralActivityTicks = 0;
  std::uint64_t reactionEvents = 0;
  Biome biome = Biome::Temperate;
  Environment environment = Environment::Laboratory;
  std::uint32_t seed = 1;
  float ambientTemperature = 0.06f;
  float ambientHumidity = 0.09f;
  int graphicsQuality = 1;
  bool heatGlowEnabled = true;
  float lightingStrength = 1.0f;
  float gravityScale = 0.70f;
  unsigned graphicsFrameCounter = 0;
  std::vector<unsigned char> glowTiles;
  std::vector<unsigned char> glowBuffer;
  std::vector<unsigned char> structuralSupport;
  std::vector<unsigned char> structuralVisited;
  std::vector<std::uint32_t> structuralGroupIds;
  std::vector<Emitter> emitters;
  int emitterTickCounter = 0;
  std::deque<std::string> recentEvents;

  void wakeAt(int x, int y);
  void swapParticles(int x1, int y1, int x2, int y2);
  bool tryMove(int x, int y, int nx, int ny, const MaterialDef &def);
  bool reactAt(int x, int y, int materialId, const LiquidMixture &mixture);
  bool transformAt(int x, int y, int materialId, const LiquidMixture &mixture);
  void updateFields();
  void updateHydrology();
  void updatePressure();
  void updateStructures();
  void updateEmitters();
  bool isStructural(int materialId) const;
  bool integrateMotion(int x, int y, const MaterialDef &material);
  bool updateGasMotion(int x, int y, const MaterialDef &material);
  void damageStructure(int x, int y, float amount);
  void logEvent(const std::string &message);
  float porosity(int materialId) const;
  void prepareAtmosphere();
  float neighborAverage(const std::vector<float> &values, int x, int y) const;
};
