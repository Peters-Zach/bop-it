#include "radio.h"
#include "config.h"
#include "game.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>

namespace {
constexpr size_t PACKET_SIZE = 36;
constexpr uint8_t PROTOCOL_VERSION = 1;
constexpr uint8_t LOCAL_ROLE = BOPIT_ROLE_WAND;
constexpr uint8_t PEER_ROLE = 1 - LOCAL_ROLE;
constexpr uint8_t EVENT_MASK = ACTION_CHARGE | ACTION_CAST;
constexpr uint8_t BROADCAST_MAC[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
constexpr UBaseType_t QUEUE_LENGTH = 8;

struct ReceivedPacket {
    radio_packet_t packet;
    uint32_t received_ms;
};

QueueHandle_t receive_queue = nullptr;
portMUX_TYPE shared_lock = portMUX_INITIALIZER_UNLOCKED;
bool initialized = false;
bool sending = false;
bool peer_seen = false;
uint32_t last_seen_ms = 0;
uint8_t peer_mac[6] = {};
uint32_t local_boot_id = 0;
uint32_t transmit_sequence = 0;
/* These are accessed only by the single Wi-Fi receive callback task. */
uint32_t peer_boot_id = 0;
uint32_t peer_sequence = 0;

void put_u32(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[i] = (uint8_t)(value >> (8u * i));
}

uint32_t get_u32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

bool valid_payload(uint8_t role, uint8_t state, uint8_t events) {
    return state <= GAME_OVER && (events & ~EVENT_MASK) == 0 &&
           (role == 1 || events == 0);
}

/* ESP-NOW callbacks run on the Wi-Fi task: no sensor, display or game calls. */
void on_receive(const esp_now_recv_info_t *info, const uint8_t *bytes, int length) {
    if (!info || !info->src_addr || !bytes || length != (int)PACKET_SIZE ||
        bytes[0] != 'B' || bytes[1] != 'I' || bytes[2] != 'T' || bytes[3] != '!' ||
        bytes[4] != PROTOCOL_VERSION || bytes[5] != PEER_ROLE ||
        get_u32(bytes + 8) != RADIO_GAME_ID || bytes[24] > 1 ||
        bytes[25] != 0 || bytes[26] != 0 || bytes[27] != 0 ||
        !valid_payload(bytes[5], bytes[6], bytes[7])) return;

    const uint32_t boot_id = get_u32(bytes + 28);
    const uint32_t sequence = get_u32(bytes + 32);
    if (boot_id == 0) return;

    portENTER_CRITICAL(&shared_lock);
    const bool have_peer = peer_seen;
    portEXIT_CRITICAL(&shared_lock);
    if (have_peer && memcmp(peer_mac, info->src_addr, sizeof(peer_mac)) != 0) return;
    if (have_peer && boot_id == peer_boot_id &&
        (int32_t)(sequence - peer_sequence) <= 0) return;

    memcpy(peer_mac, info->src_addr, sizeof(peer_mac));
    peer_boot_id = boot_id;
    peer_sequence = sequence;
    ReceivedPacket received = {};
    received.packet.session_id = get_u32(bytes + 12);
    received.packet.round_id = get_u32(bytes + 16);
    received.packet.score = get_u32(bytes + 20);
    received.packet.state = bytes[6];
    received.packet.events = bytes[7];
    received.packet.ready = bytes[24] != 0;
    received.received_ms = millis();

    portENTER_CRITICAL(&shared_lock);
    last_seen_ms = received.received_ms;
    peer_seen = true;
    portEXIT_CRITICAL(&shared_lock);

    /* Keep recent snapshots if the main loop temporarily falls behind.
     * Wand action bits are retransmitted by the app until the round changes. */
    if (xQueueSend(receive_queue, &received, 0) != pdTRUE) {
        ReceivedPacket discarded;
        xQueueReceive(receive_queue, &discarded, 0);
        xQueueSend(receive_queue, &received, 0);
    }
}

/* Signature follows the installed Arduino-ESP32 3.3.12 / ESP-IDF 5.5 API. */
void on_send(const esp_now_send_info_t *, esp_now_send_status_t) {
    portENTER_CRITICAL(&shared_lock);
    sending = false;
    portEXIT_CRITICAL(&shared_lock);
}

bool fail_init(void) {
    esp_now_deinit();
    if (receive_queue) vQueueDelete(receive_queue);
    receive_queue = nullptr;
    return false;
}
}  // namespace

bool radio_init(void) {
    if (initialized) return true;
    if (!WiFi.mode(WIFI_STA) || !WiFi.setSleep(false)) return false;
    if (esp_wifi_set_channel(RADIO_CHANNEL, WIFI_SECOND_CHAN_NONE) != ESP_OK) return false;
    receive_queue = xQueueCreate(QUEUE_LENGTH, sizeof(ReceivedPacket));
    if (!receive_queue) return false;
    if (esp_now_init() != ESP_OK) return fail_init();

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BROADCAST_MAC, sizeof(BROADCAST_MAC));
    peer.channel = RADIO_CHANNEL;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) return fail_init();
    local_boot_id = esp_random();
    if (local_boot_id == 0) local_boot_id = 1;
    if (esp_now_register_recv_cb(on_receive) != ESP_OK ||
        esp_now_register_send_cb(on_send) != ESP_OK) return fail_init();
    initialized = true;
    return true;
}

bool radio_send(const radio_packet_t *packet) {
    if (!initialized || !packet || !valid_payload(LOCAL_ROLE, packet->state, packet->events)) return false;
    portENTER_CRITICAL(&shared_lock);
    const bool busy = sending;
    if (!busy) sending = true;
    portEXIT_CRITICAL(&shared_lock);
    if (busy) return false;

    /* Explicit little-endian wire fields; never transmit a native C struct. */
    uint8_t bytes[PACKET_SIZE] = {'B', 'I', 'T', '!', PROTOCOL_VERSION, LOCAL_ROLE};
    bytes[6] = packet->state;
    bytes[7] = packet->events;
    put_u32(bytes + 8, RADIO_GAME_ID);
    put_u32(bytes + 12, packet->session_id);
    put_u32(bytes + 16, packet->round_id);
    put_u32(bytes + 20, packet->score);
    bytes[24] = packet->ready ? 1 : 0;
    put_u32(bytes + 28, local_boot_id);
    put_u32(bytes + 32, ++transmit_sequence);
    if (esp_now_send(BROADCAST_MAC, bytes, sizeof(bytes)) == ESP_OK) return true;
    portENTER_CRITICAL(&shared_lock);
    sending = false;
    portEXIT_CRITICAL(&shared_lock);
    return false;
}

bool radio_receive(radio_packet_t *packet, uint32_t *received_ms) {
    if (!initialized || !packet || !received_ms) return false;
    ReceivedPacket received;
    if (xQueueReceive(receive_queue, &received, 0) != pdTRUE) return false;
    *packet = received.packet;
    *received_ms = received.received_ms;
    return true;
}

bool radio_connected(uint32_t now) {
    portENTER_CRITICAL(&shared_lock);
    const bool seen = peer_seen;
    const uint32_t received_at = last_seen_ms;
    portEXIT_CRITICAL(&shared_lock);
    /* A receive callback can run after the caller captured now. Refresh that
     * stale snapshot, then use unsigned subtraction across millis() rollover. */
    if ((int32_t)(now - received_at) < 0) now = millis();
    return initialized && seen && (uint32_t)(now - received_at) < RADIO_TIMEOUT_MS;
}

uint32_t radio_last_seen_ms(void) {
    portENTER_CRITICAL(&shared_lock);
    const uint32_t received_at = last_seen_ms;
    portEXIT_CRITICAL(&shared_lock);
    return received_at;
}
