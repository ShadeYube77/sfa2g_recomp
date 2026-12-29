/* Reads Street Fighter Alpha Anthology (USA) data directly from the user's ISO. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
typedef struct { FILE *f; } Disc;
int      disc_open(Disc *d, const char *path);
void     disc_close(Disc *d);
int      disc_find(Disc *d, const char *name, uint64_t *off, uint32_t *size); /* root directory */
uint8_t *disc_read(Disc *d, uint64_t off, uint32_t size);                     /* malloc'd */
int      disc_cache(Disc *d, uint64_t off, uint64_t len);   /* keep this part of the ISO in memory */
int      afs_entry(Disc *d, uint64_t afs_off, int idx, uint64_t *off, uint32_t *size);
/* Capcom word-LZ (game modules): returns bytes written */
size_t   unlz_words(const uint8_t *src, size_t n, uint8_t *dst, size_t cap);
/* Capcom byte-LZ (graphics tiles) */
void     untile(const uint8_t *src, size_t n, uint8_t *dst, int outn);
