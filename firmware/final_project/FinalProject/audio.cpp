#include "audio.h"
#include "config.h"

#if !BOPIT_ROLE_WAND
#include <Arduino.h>

static bool player_ready;
static bool player_fault;
static uint16_t track_count;
static uint8_t reply[10];
static uint8_t reply_index;
static uint32_t last_byte_ms;
static uint32_t last_query_ms;
static uint32_t last_reply_ms;

// Send one DFPlayer command without waiting during a timed round.
static bool send_command(uint8_t command, uint16_t value) {
    uint8_t frame[10] = {0x7E, 0xFF, 0x06, command, 0x00,
                        static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value),
                        0, 0, 0xEF};
    uint16_t sum = 0;
    for (uint8_t i = 1; i <= 6; ++i) sum += frame[i];
    const uint16_t checksum = static_cast<uint16_t>(0u - sum);
    frame[7] = static_cast<uint8_t>(checksum >> 8);
    frame[8] = static_cast<uint8_t>(checksum);
    if (Serial1.availableForWrite() < static_cast<int>(sizeof(frame))) return false;
    return Serial1.write(frame, sizeof(frame)) == sizeof(frame);
}

static void read_response() {
    if (reply[1] != 0xFF || reply[2] != 0x06 || reply[9] != 0xEF) return;
    uint16_t sum = 0;
    for (uint8_t i = 1; i <= 6; ++i) sum += reply[i];
    const uint16_t checksum = static_cast<uint16_t>(
        (static_cast<uint16_t>(reply[7]) << 8) | reply[8]);
    if (static_cast<uint16_t>(sum + checksum) != 0) return;

    const uint8_t command = reply[3];
    const uint16_t value = static_cast<uint16_t>(
        (static_cast<uint16_t>(reply[5]) << 8) | reply[6]);
    if (command == 0x48) {
        // A file-count reply confirms the player can read the SD card.
        last_reply_ms = millis();
        track_count = value;
        player_ready = value >= 3u && !player_fault;
    } else if (command == 0x40 || (command == 0x3B && (value & 0x02u) != 0)) {
        player_fault = true;
        player_ready = false;
        Serial0.println("DFPlayer error/card removed. Check /mp3/0001-0003.mp3, then reset.");
    }
}

bool audio_init() {
    Serial1.setTxBufferSize(128);
    Serial1.begin(9600, SERIAL_8N1, BOOK_AUDIO_RX_PIN, BOOK_AUDIO_TX_PIN);
    player_ready = false;
    player_fault = false;
    reply_index = 0;
    delay(1200); // Setup only: allow the card to power up.
    while (Serial1.available()) Serial1.read();
    if (!send_command(0x0C, 0)) return false; // Reset the player.
    delay(1500);
    if (!send_command(0x09, 2)) return false; // Select the SD card.
    delay(250);
    if (!send_command(0x06, BOOK_AUDIO_VOLUME)) return false;
    delay(100);

    last_query_ms = millis() - 1500u;
    const uint32_t started = millis();
    do {
        audio_update();
        if (player_ready) return true;
        if (player_fault) break;
        delay(1);
    } while (millis() - started < 2000u);
    Serial0.println("DFPlayer not ready: need UART response and at least three SD tracks.");
    return false;
}

bool audio_ready() {
    return player_ready && !player_fault && millis() - last_reply_ms < 4000u;
}

static bool play_optional_track(uint16_t track) {
    return audio_ready() && track_count >= track && send_command(0x12, track);
}

bool audio_start_reminder() { return play_optional_track(4); }
bool audio_game_over() { return play_optional_track(5); }

bool audio_prompt(action_t action) {
    if (!audio_ready()) return false;
    // Files in the SD card's /mp3 folder match these track numbers.
    switch (action) {
        case ACTION_CHARGE: return send_command(0x12, 1);
        case ACTION_LEARN: return send_command(0x12, 2);
        case ACTION_CAST: return send_command(0x12, 3);
        default: return false;
    }
}

void audio_update() {
    const uint32_t now = millis();
    if (reply_index && now - last_byte_ms > 100u) reply_index = 0;
    // Limit each poll so noisy UART data cannot hold up the game loop.
    for (uint8_t count = 0; count < 64 && Serial1.available(); ++count) {
        const uint8_t value = static_cast<uint8_t>(Serial1.read());
        last_byte_ms = now;
        if (reply_index == 0 && value != 0x7E) continue;
        reply[reply_index++] = value;
        if (reply_index == sizeof(reply)) {
            read_response();
            reply_index = 0;
        }
    }
    if (!player_fault && now - last_query_ms >= 1500u) {
        if (send_command(0x48, 0)) last_query_ms = now;
    }
}

void audio_stop() { (void)send_command(0x16, 0); }
#endif
