#include "protocol.h"
#include <string.h>
#ifdef __AVR__
#include <avr/pgmspace.h>
#else
#define PROGMEM
#define memcpy_P memcpy
#endif

/* Bootstrap value confirmed independently in the V4.7 host and Entry V12.
 * This is protocol compatibility material, not a firmware update key path.
 */
static const uint8_t bootstrap[16] PROGMEM = {
  7, 8, 12, 67, 54, 87, 89, 54, 32, 12, 9, 0, 0, 0, 0, 0
};

void dx_session_reset(dx_session *s) { memset(s, 0, sizeof(*s)); }

uint8_t dx_checksum(const uint8_t *bytes, uint8_t count) {
  uint8_t sum = 0;
  while (count--) sum = (uint8_t)(sum + *bytes++);
  return sum;
}

static dx_result validate(const uint8_t p[64]) {
  /* length counts command + token + payload, excludes byte 0 and checksum. */
  if (p[0] < 2 || p[0] > 62) return DX_BAD_LENGTH;
  if (dx_checksum(p + 1, p[0]) != p[63]) return DX_BAD_CHECKSUM;
  return DX_OK;
}

dx_result dx_decode(const dx_session *s, const uint8_t *wire,
                    size_t size, uint8_t plain[64]) {
  uint8_t candidate[64];
  dx_result result;
  if (!s || !wire || !plain) return DX_BAD_ARGUMENT;
  if (size != 64) return DX_BAD_SIZE;
  memcpy(candidate, wire, sizeof(candidate));
  result = validate(candidate);
  /* Only exact bootstrap framing may bypass session encryption. */
  if ((candidate[1] == 1 && (candidate[0] == 18 || candidate[0] == 42) && result == DX_OK) ||
      (candidate[1] == 0x15 && result == DX_OK)) {
    memcpy(plain, candidate, sizeof(candidate));
    return DX_OK;
  }
  if (!s->established) return DX_NO_SESSION;
  for (uint8_t i = 0; i < 64; i += 16)
    AES_ECB_decrypt(&s->cipher, candidate + i);
  result = validate(candidate);
  if (result == DX_OK) memcpy(plain, candidate, sizeof(candidate));
  return result;
}

dx_result dx_readonly_exchange(dx_session *s, const uint8_t *wire,
                              size_t size, const char *model, uint8_t reply[64]) {
  uint8_t p[64], out[64] = {0};
  dx_result result;
  if (!s || !wire || !model || !reply) return DX_BAD_ARGUMENT;
  result = dx_decode(s, wire, size, p);
  if (result != DX_OK) return result;
  out[0] = 2; out[1] = p[1]; out[2] = p[2];
  if (p[1] == 1) {
    uint8_t key[16], boot[16];
    /* A fresh plaintext handshake restarts the session. A failed UI startup
     * or closed HID handle must not require physically unplugging the AVR. */
    memcpy_P(boot, bootstrap, sizeof(boot));
    AES_init_ctx(&s->cipher, boot);
    memcpy(key, p + 3, sizeof(key));
    /* App sends the random seed in clear and uses AES(bootstrap, seed) as
     * the session key. It does NOT send an encrypted seed to decrypt. */
    AES_ECB_encrypt(&s->cipher, key);
    AES_init_ctx(&s->cipher, key);
    s->established = 1;
    memset(key, 0, sizeof(key));
    memset(boot, 0, sizeof(boot));
  } else if (p[1] == 2) {
    size_t length = 0;
    if (p[0] != 2) return DX_BAD_LENGTH;
    /* Include a zero terminator in the padded reply, not in declared length. */
    while (length <= DX_MAX_PAYLOAD && model[length]) ++length;
    if (length > DX_MAX_PAYLOAD) return DX_BAD_LENGTH;
    out[0] = (uint8_t)(2 + length);
    memcpy(out + 3, model, length);
  } else {
    /* Includes 0x0e settings writes, 0x14 state changes, 0x0a flash access,
     * 0x20 boot/update paths and all commands not yet specified. */
    return DX_UNSUPPORTED;
  }
  out[63] = dx_checksum(out + 1, out[0]);
  for (uint8_t i = 0; i < 64; i += 16)
    AES_ECB_encrypt(&s->cipher, out + i);
  memcpy(reply, out, sizeof(out));
  return DX_OK;
}

dx_result dx_config_words(const uint8_t p[64], uint16_t words[25]) {
  if (!p || !words) return DX_BAD_ARGUMENT;
  dx_result result = validate(p);
  if (result != DX_OK) return result;
  if (p[1] != 0x0e || p[3] != 1) return DX_UNSUPPORTED;
  if (p[0] != 53) return DX_BAD_LENGTH;
  for (uint8_t i = 0; i < 25; ++i)
    words[i] = (uint16_t)p[4 + 2*i] | ((uint16_t)p[5 + 2*i] << 8);
  return DX_OK;
}

dx_result dx_settings_exchange(dx_session *s, const uint8_t *wire, size_t size,
                              const dx_settings_backend *backend, uint8_t reply[64]) {
  uint8_t p[64], out[64] = {0};
  uint16_t words[25];
  int accepted = 0;
  if (!s || !wire || !reply) return DX_BAD_ARGUMENT;
  dx_result result = dx_decode(s, wire, size, p);
  if (result != DX_OK) return result;
  if (!s->established) return DX_NO_SESSION;
  if (p[1] == 0x0e && backend) {
    if (p[0] == 3 && p[3] == 0 && backend->read) {
      accepted = backend->read(backend->context, words);
      if (accepted) {
        out[0] = 53; out[1] = 0x0e; out[2] = p[2]; out[3] = 0;
        for (uint8_t i = 0; i < 25; ++i) {
          out[4+2*i] = (uint8_t)words[i];
          out[5+2*i] = (uint8_t)(words[i] >> 8);
        }
      }
    } else if (dx_config_words(p, words) == DX_OK && backend->write) {
      accepted = backend->write(backend->context, words);
      if (accepted) {
        out[0] = 3; out[1] = 0x0e; out[2] = p[2]; out[3] = 1;
      }
    }
  }
  if (!accepted) {
    /* Entry V12 0xb518: error command 5, same token, error value 1.
     * In particular, update/reset commands never call the settings backend.
     */
    out[0] = 3; out[1] = 5; out[2] = p[2]; out[3] = 1;
  }
  out[63] = dx_checksum(out+1, out[0]);
  for (uint8_t i = 0; i < 64; i += 16) AES_ECB_encrypt(&s->cipher, out+i);
  memcpy(reply, out, sizeof(out));
  return DX_OK;
}
