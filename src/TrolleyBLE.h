#pragma once
#include "TrolleyProtocol.h"

namespace TrolleyBLE {
bool begin(const TrolleyProtocol::State& initialState);
bool connected();
// Only call from the Arduino loop: callbacks never touch motor, LEDs, or audio.
void poll(TrolleyProtocol::State (*readState)(), void (*apply)(const TrolleyProtocol::Command&));
void publish(const TrolleyProtocol::State& state);
}
