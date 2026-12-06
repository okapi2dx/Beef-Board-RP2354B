#ifndef BEEF_DXOLLER_PROTOCOL_H
#define BEEF_DXOLLER_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#include "vendor/aes.h"

enum { DX_PACKET_SIZE = 64, DX_MAX_PAYLOAD = 60 };
typedef enum {
  DX_OK = 0, DX_BAD_SIZE, DX_BAD_CHECKSUM, DX_BAD_LENGTH,
  DX_NO_SESSION, DX_UNSUPPORTED, DX_BAD_ARGUMENT
} dx_result;

/* Transport independent prototype. No USB, EEPROM, GPIO, reset or flash access.
 * Caller owns serialization and must reset on USB disconnect/reconfiguration.
 * Never call directly from a USB ISR: a 64-byte AES operation is synchronous.
 */
typedef struct {
  struct AES_ctx cipher;
  uint8_t established;
} dx_session;

void dx_session_reset(dx_session *session);
uint8_t dx_checksum(const uint8_t *bytes, uint8_t count);
/* Decode app output without the Windows report-ID placeholder. Handshake is
 * plaintext with a random seed inside it; 0x15 is also plaintext.
 * On failure, neither session nor caller's output is changed.
 */
dx_result dx_decode(const dx_session *session, const uint8_t *wire,
                    size_t size, uint8_t plain[DX_PACKET_SIZE]);
/* Only handshake (1) and model read (2) are enabled. All writes, reset and
 * firmware commands are explicitly unsupported. Model is caller supplied;
 * settings are handled separately by the caller through the checked adapter.
 * On error, output and session remain untouched.
 */
dx_result dx_readonly_exchange(dx_session *session, const uint8_t *wire,
                              size_t size, const char *model,
                              uint8_t reply[DX_PACKET_SIZE]);
/* Checked helpers for later settings translation. No settings are applied. */
dx_result dx_config_words(const uint8_t plain[DX_PACKET_SIZE],
                          uint16_t words[25]);

/* Backend must validate ALL words before changing anything; return nonzero
 * only after applying the entire transaction. A NULL callback rejects access.
 * This layer never owns EEPROM or flash. Writes to unknown commands cannot
 * reach the backend. Return DX_OK means a reply was encoded, including a
 * native command-5 error reply; it does not mean a setting was accepted.
 */
typedef int (*dx_settings_read)(void *context, uint16_t words[25]);
typedef int (*dx_settings_write)(void *context, const uint16_t words[25]);
typedef struct {
  void *context;
  dx_settings_read read;
  dx_settings_write write;
} dx_settings_backend;
dx_result dx_settings_exchange(dx_session *session, const uint8_t *wire,
                              size_t size, const dx_settings_backend *backend,
                              uint8_t reply[DX_PACKET_SIZE]);

#ifdef __cplusplus
}
#endif
#endif
