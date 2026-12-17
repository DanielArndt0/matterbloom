#pragma once
#include "PressureSolver.h"
#include <string>

std::shared_ptr<PressureSolver::Backend> createGpuPressureBackend(std::size_t minimumRows = 32768);
bool checkGpuPressure(std::string &report);
