#pragma once
#include "shared.h"

// Блокирует поток, пока окно не закроют или не выставят sh.stop.
void run_gui(SharedData& sh);
