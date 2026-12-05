// GaugeApp.cpp contains the display and application logic.
// Wican.cpp reads AutoPID over BLE. Board.h contains the hardware pin map.
void beginGauge();
void tickGauge();

void setup() { beginGauge(); }
void loop() { tickGauge(); }
