/*
 * tbcompress.h
 *
 * Compressed files: one .rmob, one .dto and one .xtra per TBFile, covering all its patterns and both sides to play.
 *
 * Positions are ordered by slow index (boardToSlowIndex) and cut in blocks, which are independent. The header gives the number of positions of a block:
 *   .rmob : COMPRESSED_RMOB_BLOCK, in the format of tbpairs.h, as a chess program has to read single scores quickly
 *   .dto  : COMPRESSED_BLOCK, as an .xz stream
 *   .xtra : COMPRESSED_XTRA_BLOCK, as an .xz stream. Less, as positions take more space
 *
 *   CompressedHeader
 *   CompressedBlock blocks[nBlocks]
 *   the compressed blocks
 *
 * Blocks of .rmob files start at a multiple of 64 bytes (a cache line). Content of a block of n positions, once decompressed:
 *   .rmob : n bytes, encodeFromRmob(rmob)
 *   .dto  : n low bytes and n high bytes of the dto, then n low bytes and n high bytes of the hold (see isBetterOutcome in tbgen.c)
 *   .xtra : a byte for the mode (below), n bytes with the number of alpha entries (COMPRESSED_XTRA_INDEPENDENT if the value is the one after a
 *           reset whatever the accrual), n bytes with the number of beta entries, then for the m entries of the block, in the order of the
 *           .xtraU file (see tbgen.h), m accrual bytes, m rmob bytes, m low bytes and m high bytes of the dto and flag,
 *           m low bytes and m high bytes of the hold
 *
 * Entries of the .xtra file are the ones of the .xtraU file, without the ones which can be found again:
 *   - With an accrual lower than the score after a reset (in absolute value), the value is always the one after a reset. It is in the .rmob and
 *     .dto files, and these entries are left out
 *   - Otherwise, for accruals above the first entry, the value is the accrual itself, with a distance of 0
 * In mode COMPRESSED_XTRA_DIFFERENCES, rmob, dto and hold are differences with the ones after a reset, modulo 256, 2048 and 65536, except for entries with the
 * XTRA_TRACKS flag, whose dto and hold are written as they are. The mode of each block is the one which takes less space.
 *
 * Slow indices which are not a legal position (slowIndexToBoard returns 0) hold arbitrary values, chosen to compress well.
 */

#ifndef TBCOMPRESS_H_
#define TBCOMPRESS_H_

#include <stdint.h>

#include "tb.h"

#define COMPRESSED_MAGIC 0x43425452u //"RTBC"
#define COMPRESSED_DTO_VERSION 5u //version 1 had no hold, version 2 did not tell whether the end is forced
#define COMPRESSED_RMOB_VERSION 2u //version 1 had .xz streams
#define COMPRESSED_XTRA_VERSION 6u //version 1 had all the entries, version 2 no hold, version 3 did not tell whether the end is forced
#define COMPRESSED_FORMAT(type) (((type) == COMPRESSED_RMOB) ? COMPRESSED_RMOB_VERSION : ((type) == COMPRESSED_XTRA) ? COMPRESSED_XTRA_VERSION : COMPRESSED_DTO_VERSION)
#define COMPRESSED_RMOB_BLOCK 2097152u //has to be a multiple of COMPRESSED_BLOCK
#define COMPRESSED_RMOB_ALIGNMENT 64u
#define COMPRESSED_BLOCK 65536u
#define COMPRESSED_XTRA_BLOCK 4096u //has to divide COMPRESSED_BLOCK

enum {
	COMPRESSED_RMOB = 0, COMPRESSED_DTO = 1, COMPRESSED_XTRA = 2, COMPRESSED_TYPES = 3
};

#define COMPRESSED_XTRA_PLAIN 0
#define COMPRESSED_XTRA_DIFFERENCES 1
#define COMPRESSED_XTRA_INDEPENDENT 255

typedef struct CompressedHeader
{
	uint32_t magic;
	uint32_t version;
	uint32_t type; //COMPRESSED_RMOB, COMPRESSED_DTO or COMPRESSED_XTRA
	uint32_t blockPositions;
	uint64_t size[2]; //slow indices with White and Black to play, the latter is 0 if the material is symmetric
	uint64_t nBlocks;
	uint8_t materialKey[2][5];
	uint8_t padding[6];
} CompressedHeader;

typedef struct CompressedBlock
{
	uint64_t offset; //from the start of the file
	uint32_t compressedSize;
	uint32_t rawSize;
} CompressedBlock;

void saveCompressed(TBFile* file);

#endif /* TBCOMPRESS_H_ */
