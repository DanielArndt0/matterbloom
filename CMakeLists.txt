cmake_minimum_required(VERSION 3.22)
project(Matterbloom VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.0)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "Minimum policy compatibility" FORCE)
endif()

if(MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zc:char8_t-")
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries" FORCE)

set(BOX2D_SAMPLES OFF CACHE BOOL "No samples" FORCE)
set(BOX2D_UNIT_TESTS OFF CACHE BOOL "No upstream tests" FORCE)
set(BOX2D_BENCHMARKS OFF CACHE BOOL "No upstream benchmarks" FORCE)
set(BOX2D_AVX2 OFF CACHE BOOL "Portable CPU instructions" FORCE)
add_subdirectory(vendor/box2d vendor-box2d)

if(NOT WIN32)
    find_package(Threads REQUIRED)
    set(MATTERBLOOM_THREADS Threads::Threads)
endif()

set(MATTERBLOOM_CORE
    src/WorldEngine.cpp src/WorldEnvironment.cpp src/WorldPhysics.cpp
    src/WorldGas.cpp src/WorldExperiments.cpp src/WorldPersistence.cpp
    src/CpuParallel.cpp src/RigidBodySystem.cpp src/LiquidSolver.cpp src/PressureSolver.cpp src/SurfaceRenderer.cpp
    src/Chunk.cpp src/ConstructionTools.cpp src/WindField.cpp src/Electricity.cpp
    src/MaterialCuring.cpp src/SandboxObjects.cpp src/WorldSandbox.cpp
    src/Anatomy.cpp src/ProjectileSystem.cpp)
option(MATTERBLOOM_HEADLESS "Build native simulation tests without GUI dependencies" OFF)
if(MATTERBLOOM_HEADLESS)
    enable_testing()
    add_library(matterbloom-headless-core STATIC ${MATTERBLOOM_CORE} tests/MaterialDBFake.cpp)
    target_include_directories(matterbloom-headless-core PUBLIC tests/fakes src)
    target_compile_definitions(matterbloom-headless-core PUBLIC MATTERBLOOM_HEADLESS)
    target_link_libraries(matterbloom-headless-core PUBLIC box2d::box2d ${MATTERBLOOM_THREADS})
    foreach(test WorldSmokeTest ChemistryTest PhysicsTest FlowAimUnitsTest
            Matterbloom011Test Matterbloom0113Test Matterbloom0114Test FixedStepTest
            StructuralCadenceTest SupportTorqueTest LiquidDrainTest GasTransportTest
            CpuParallelTest LiquidParallelTest SimulationPacerTest CanonicalPacerTest CanonicalStepTest PlayablePhysicsTest RigidBodySystemTest LiquidVolumeTest
            SurfaceGeometryTest ContinuousIntegrationTest PressureSolverTest ThermalIntegrationTest GridMatchingTest SplashIntegrationTest
            AqueousMixingTest AqueousPersistenceTest LaboratoryCatalogTest LaboratoryModeTest LaboratoryToolsTest
            HumanMotionTest HumanStateTest WeaponFeedbackTest
            AnatomyTest ProjectileSystemTest ObjectsPersistenceTest
            WindFieldTest ElectricityTest SandboxObjectsTest NativePrefabTest PrefabImpactTest ImpactResponseTest FractureFrameTest FractureFramePersistenceTest LiquidCflRangeTest RigidCreationTest MaterialCuringTest SandboxIntegrationTest
            ConstructionToolsTest MultiphaseTest MixturePersistenceTest PhysicalEventsTest)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test}.cpp")
            add_executable(${test} tests/${test}.cpp)
            target_link_libraries(${test} PRIVATE matterbloom-headless-core)
            if(MSVC)
                target_compile_options(${test} PRIVATE /UNDEBUG)
            else()
                target_compile_options(${test} PRIVATE -UNDEBUG)
            endif()
            add_test(NAME ${test} COMMAND ${test})
        endif()
    endforeach()
    foreach(threads 1 4 8)
        add_test(NAME LiquidParallelThreads${threads}
            COMMAND LiquidParallelTest "${CMAKE_CURRENT_BINARY_DIR}/liquid-parity-${threads}.bin")
        set_tests_properties(LiquidParallelThreads${threads} PROPERTIES
            ENVIRONMENT "MATTERBLOOM_CPU_THREADS=${threads}" FIXTURES_SETUP LiquidParity)
    endforeach()
    foreach(threads 4 8)
        add_test(NAME LiquidParallelParity${threads} COMMAND ${CMAKE_COMMAND} -E compare_files
            "${CMAKE_CURRENT_BINARY_DIR}/liquid-parity-1.bin"
            "${CMAKE_CURRENT_BINARY_DIR}/liquid-parity-${threads}.bin")
        set_tests_properties(LiquidParallelParity${threads} PROPERTIES FIXTURES_REQUIRED LiquidParity)
    endforeach()
    foreach(benchmark TimingBenchmark Benchmark FragmentationBenchmark LiquidSolverBenchmark RigidCreationBenchmark)
        add_executable(${benchmark} tests/${benchmark}.cpp)
        target_link_libraries(${benchmark} PRIVATE matterbloom-headless-core)
    endforeach()
    return()
endif()

include(FetchContent)
FetchContent_Declare(
    SFML
    GIT_REPOSITORY https://github.com/SFML/SFML.git
    GIT_TAG        2.6.2
)
FetchContent_MakeAvailable(SFML)

FetchContent_Declare(
    ImGui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.88
)
FetchContent_MakeAvailable(ImGui)

set(SFML_DIR ${sfml_BINARY_DIR})
set(IMGUI_DIR ${imgui_SOURCE_DIR})
set(IMGUI_SFML_FIND_SFML OFF CACHE BOOL "Don't use find_package for SFML" FORCE)

FetchContent_Declare(
    ImGui-SFML
    GIT_REPOSITORY https://github.com/SFML/imgui-sfml.git
    GIT_TAG        v2.5
)
FetchContent_MakeAvailable(ImGui-SFML)

FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.2
)
FetchContent_MakeAvailable(json)

set(SOURCES src/App.cpp src/MaterialDB.cpp src/GpuPressureSolver.cpp src/GpuPhysicsValidation.cpp src/PhysicalAudio.cpp src/SandboxEffects.cpp ${MATTERBLOOM_CORE})

add_executable(Matterbloom ${SOURCES})

target_include_directories(Matterbloom PRIVATE src)
target_link_libraries(Matterbloom PRIVATE box2d::box2d ${MATTERBLOOM_THREADS} sfml-graphics sfml-window sfml-system sfml-audio ImGui-SFML::ImGui-SFML nlohmann_json::nlohmann_json)

if(WIN32)
    enable_language(RC)
    set(MATTERBLOOM_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/matterbloom.ico")
    configure_file(src/AppIcon.rc "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.rc" @ONLY)
    add_library(matterbloom-icon OBJECT "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.rc")
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.rc" PROPERTY OBJECT_DEPENDS "${MATTERBLOOM_APP_ICON}")
    target_sources(Matterbloom PRIVATE $<TARGET_OBJECTS:matterbloom-icon>)
    # The Windows SDK provides OpenGL 1.1, but not GL/glext.h.
    # Use the pinned Khronos extension headers for this target only.
    target_include_directories(Matterbloom PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/khronos/include")
    target_link_libraries(Matterbloom PRIVATE comdlg32 opengl32)
endif()

add_custom_command(TARGET Matterbloom POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/box2d/LICENSE"
        "$<TARGET_FILE_DIR:Matterbloom>/BOX2D-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/materials.json"
        "$<TARGET_FILE_DIR:Matterbloom>/materials.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/reactions.json"
        "$<TARGET_FILE_DIR:Matterbloom>/reactions.json"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:Matterbloom>/assets"
)
