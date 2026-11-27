/*
    Name:        inflate.h
    Description: DEFLATE (RFC 1951) decompression and CRC-32, for reading the player's ROM set .zip files
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
*/
#ifndef GUNBALL_INFLATE_H
#define GUNBALL_INFLATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Decompress raw DEFLATE stream 'in' into 'out'. Returns output byte count, or -1 on error. */
long gb_inflate(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size);

/* ISO-HDLC / ZIP CRC-32 (reflected polynomial 0xEDB88320). */
uint32_t gb_crc32(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
