#ifndef BOPIT_TEST_ESP_RANDOM_H
#define BOPIT_TEST_ESP_RANDOM_H
#include <cstdint>
// Deterministic selection makes the book's integration tests repeatable.
inline uint32_t esp_random() { return 0; }
#endif
