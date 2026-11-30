/**
 * comms.h - WebSocket + JSON protocol + telemetrie (issue #20 / #32)
 */
#ifndef COMMS_H
#define COMMS_H

#include <ESPAsyncWebServer.h>

void ws_on_event(AsyncWebSocket *server, AsyncWebSocketClient *client,
                 AwsEventType type, void *arg, uint8_t *data, size_t len);
void handle_ws_command(const char* json_str);
void send_telemetry();

// issue #30: verzendperiode in ms voor de instelbare telemetrie-rate `{"tlm":N}`.
uint32_t telemetry_period_ms();

#endif // COMMS_H
