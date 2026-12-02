#ifndef BOPIT_TEST_WIRE_H
#define BOPIT_TEST_WIRE_H
// Only bus setup is used here; the test replaces the IMU component interface.
struct TestWire {
    bool begin(int, int, unsigned long) { return true; }
    void setTimeOut(unsigned) {}
};
inline TestWire Wire;
#endif
