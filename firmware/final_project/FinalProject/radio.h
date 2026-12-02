#ifndef BOPIT_RADIO_H
#define BOPIT_RADIO_H

#include <stdint.h>

/* Book owns session, round, score and state. Wand echoes them with its events. */
struct radio_packet_t {
    uint32_t session_id;
    uint32_t round_id;
    uint32_t score;
    uint8_t state;
    uint8_t events;
    bool ready;
};

/* Locks the first valid opposite-role sender until this board is reset.
 * Both boards need matching RADIO_GAME_ID and RADIO_CHANNEL in config.h.
 * This is an unencrypted, local prototype link; it is not authentication. */
bool radio_init(void);
/* Nonblocking. False means unavailable/busy; retry on the next send interval.
 * True means queued for transmission, not acknowledged by the other app. */
bool radio_send(const radio_packet_t *packet);
/* Drain from the main loop. received_ms is the local receipt time, not sender time. */
bool radio_receive(radio_packet_t *packet, uint32_t *received_ms);
/* Heartbeat only: application must also check ready and session/round IDs. */
bool radio_connected(uint32_t now);
uint32_t radio_last_seen_ms(void);

#endif
