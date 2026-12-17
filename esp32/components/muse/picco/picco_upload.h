/* BOOX Picco — Wi-Fi upload page: send manga/books from a phone browser
 * straight to the SD card, no computer and no Drive round trip. */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start/stop the little HTTP server on port 80. Returns false if Wi-Fi is
 * down or the server could not start. */
bool picco_upload_start(void);
void picco_upload_stop(void);
bool picco_upload_running(void);
/* "http://192.168.x.y/" while running, else "". */
void picco_upload_url(char *out, size_t cap);
/* Files received since the server started, and the last one's name. */
int picco_upload_count(void);
void picco_upload_last(char *out, size_t cap);

#ifdef __cplusplus
}
#endif
