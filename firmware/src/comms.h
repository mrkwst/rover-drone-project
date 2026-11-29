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

#endif // COMMS_H
