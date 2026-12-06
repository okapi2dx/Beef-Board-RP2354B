#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
void rp_dx_init(uint16_t buttons);
bool rp_dx_enabled(void);
const uint8_t *rp_dx_config(void);
void rp_dx_task(uint32_t now);
void rp_dx_scan(int32_t delta,uint32_t now,uint16_t buttons,uint32_t transitions,uint8_t *position,int8_t *direction);
uint8_t rp_dx_ring_level(void);
uint8_t rp_dx_host_flags(void);
bool rp_dx_reports(uint16_t buttons,uint32_t now);
void rp_dx_rgb(uint32_t now,uint8_t ring_count,uint8_t bar_count,void *ring,void *bar);
uint16_t rp_dx_get(uint8_t instance,uint8_t id,uint8_t type,uint8_t *buffer,uint16_t size);
bool rp_dx_set(uint8_t instance,uint8_t id,uint8_t type,const uint8_t *buffer,uint16_t size);
#ifdef __cplusplus
}
#endif
