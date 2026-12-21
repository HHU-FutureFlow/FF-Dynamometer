/**
 * @file fw_crc.h
 * @brief IEEE 802.3 CRC-32 and CRC-16/CCITT-FALSE helpers.
 */
#ifndef FW_CRC_H
#define FW_CRC_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Update running IEEE 802.3 CRC-32 state.
 * Pass 0xFFFFFFFFU initially and XOR result with 0xFFFFFFFFU when finished.
 */
uint32_t fw_crc32_update(uint32_t crc, const uint8_t *data, size_t len);

/**
 * @brief Compute IEEE 802.3 CRC-32 over a contiguous buffer.
 */
uint32_t fw_crc32(const uint8_t *data, size_t len);

/**
 * @brief Compute CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF).
 */
uint16_t fw_crc16_ccitt(const uint8_t *data, size_t len);

#endif /* FW_CRC_H */
