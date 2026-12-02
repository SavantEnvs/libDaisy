// Host stand-in for libDaisy's umbrella "daisy.h" (which pulls in the whole STM32 HAL), placed
// ahead of src/ on the include path for the WavPlayer harness only. util/WavPlayer.h needs from
// it just daisy_core.h (s162f), util/FIFO.h and the three CMSIS core intrinsics it uses to guard
// FIFO pushes against the audio IRQ; on a single-threaded host those are no-ops.
#pragma once
#include <algorithm>
#include <cmath> // daisy.h reaches <cmath> through the HAL/DSP headers; WavPlayer uses std::pow
#include <cstdint>
#include "daisy_core.h"
#include "util/FIFO.h"

static inline uint32_t __get_PRIMASK(void) { return 0; }
static inline void     __set_PRIMASK(uint32_t) {}
static inline void     __disable_irq(void) {}
