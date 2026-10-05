/*
 * checksum.h - a fast 32-bit checksum (FNV-1a over 32-bit words), to
 * notice data that changed in memory when it shouldn't have.
 *
 * Not for files on disk or anything an attacker controls: it only has to
 * catch accidents. About 2 ms per MB on the Wii.
 */
#ifndef GUAR_CORE_CHECKSUM_H
#define GUAR_CORE_CHECKSUM_H

#include <stddef.h>
#include <stdint.h>

#define CHECKSUM_START 2166136261u

/* Continues a checksum with more data (start from CHECKSUM_START). 'data'
 * must be 4-byte aligned. */
uint32_t checksum_add(uint32_t sum, const void *data, size_t size);

#endif
