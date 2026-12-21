#include "dolphin/ms.h"

#include "../../input.hpp"

extern "C" void MSRead(MSStatus* status) { *status = aurora::input::mouse_read(); }
