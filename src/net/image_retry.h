#pragma once

/* Pure failed-thumbnail retry scheduling. No SDL or network dependency, so the
 * backoff can be checked by the host tests. Unsigned subtraction makes the due
 * check safe across SDL tick wraparound. */

#include <stdbool.h>
#include <stdint.h>

/* failures counts failed attempts already made for one URL. Zero-delay or an
 * exhausted count means no retry. The delay doubles until it reaches max_ms. */
uint32_t lumen_image_retry_delay(uint8_t failures, uint8_t max_failures,
                                 uint32_t base_ms, uint32_t max_ms);
bool lumen_image_retry_due(uint8_t failures, uint32_t failed_at, uint32_t now,
                           uint8_t max_failures, uint32_t base_ms,
                           uint32_t max_ms);

/* Record one failed attempt, capped at max_failures. Pointers are optional so
 * the transition can be checked without a cache. A successful network fetch is
 * not a successful thumbnail: only call the clear helper after decode succeeds,
 * otherwise repeated decode failures never grow the backoff. */
void lumen_image_retry_fail(uint8_t *failures, uint32_t *failed_at, uint32_t now,
                            uint8_t max_failures);
void lumen_image_retry_clear(uint8_t *failures, uint32_t *failed_at);
