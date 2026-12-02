#ifndef BOPIT_TEST_ARDUINO_H
#define BOPIT_TEST_ARDUINO_H

#include <cstdint>

// Just the Arduino pins, clock, and console used by the host-tested code.
inline uint32_t test_clock_ms = 0;
inline uint16_t test_analog[64] = {};
inline int test_digital[64] = {};
constexpr int INPUT = 0;
constexpr int INPUT_PULLUP = 1;
constexpr int LOW = 0;
constexpr int HIGH = 1;
constexpr int ADC_11db = 3;

inline uint32_t millis() { return test_clock_ms; }
inline void delay(uint32_t duration) { test_clock_ms += duration; }
inline void pinMode(int, int) {}
inline void analogReadResolution(int) {}
inline void analogSetPinAttenuation(int, int) {}
inline uint16_t analogRead(int pin) { return test_analog[pin]; }
inline int digitalRead(int pin) { return test_digital[pin]; }
void rgbLedWrite(int pin, uint8_t red, uint8_t green, uint8_t blue);

struct TestSerial {
    int next = -1;
    void begin(unsigned long) {}
    int available() const { return next >= 0; }
    int read() { const int value = next; next = -1; return value; }
    template<typename T> void print(const T &) {}
    template<typename T> void println(const T &) {}
    void println() {}
};
inline TestSerial Serial;
inline TestSerial Serial0;
#endif
