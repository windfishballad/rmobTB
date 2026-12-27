/*
 * tbgen.h
 *
 *  Created on: Feb 9, 2025
 *      Author: david
 */

#ifndef TBGEN_H_
#define TBGEN_H_

#include <stdint.h>
#include <stdlib.h>
#include <pthread.h>

#include "types.h"
#include "board.h"
#include "tb.h"

extern char rmobPath[1000];
extern char dtoPath[1000];
extern char xtraPath[1000];
extern char tempRmobPath[1000];
extern char tempDtoPath[1000];
extern char tempXtraPath[1000];

int prepareFolders(void);

void processFile(TBFile* file);

//Makes all the tables up to a number of pieces. With resume, only what is not finished yet (see tbresume.h)

void generateTables(int cardinality, int resume);

//Positions solved by a single thread during a pass

typedef struct WorkChunk
{
	uint64_t firstIndex;
	uint64_t nIndices;
	uint64_t unset; //chunks without unset positions are skipped
} WorkChunk;

//A side to play of the pattern being solved

typedef struct SideWork
{
	TBPattern* pattern;
	TBPattern* otherSide;
	WorkChunk* chunks;
	uint64_t nChunks;
	uint64_t unset; //after the last pass
	uint64_t nLegal;
	TBStats** stats; //of each thread
	int8_t rmobThreshold;
	uint16_t dtoThreshold;
	int allPositions; //for the first pass, otherwise only marked positions are computed
} SideWork;

//What a thread works on: a chunk while solving, or its part of the pattern for the extra data

typedef struct ThreadData
{
	uint64_t firstIndex;
	uint64_t nIndices;
	uint64_t nLegal;
	uint64_t unset;
	uint64_t updated;
	TBPattern* pattern;
	TBPattern* otherSide;
	TBStats* stats;
	int8_t rmobThreshold;
	uint16_t dtoThreshold;
	int allPositions; //for the first pass, otherwise only marked positions are computed
	int8_t accrual;
	struct XtraLog* xtraLog; //NULL if the extra data of this side is not saved
	struct XtraChunk* xtraChunks; //parts of the log written by this thread
	int nXtraChunks, maxXtraChunks;
	int nWrittenChunks; //the next ones are still in xtraWords
	uint32_t* xtraWords; //only written to the log once full, as threads have to wait for each other to write to the same file
	uint32_t nXtraWords;
	int xtraDone; //all the positions of the thread have their final value recorded in the extra data
	int numaNode;

} ThreadData;


typedef struct ThreadWriteData
{
	char path[1100];
	char* buffer;
	uint64_t size;
} ThreadWriteData;

/*
 * Extra data: value of a path dependent position when it is reached with an accrual tighter than its natural one.
 *
 * Each position has two lists of uint64_t entries, by decreasing accrual, stored alpha entries first, then beta entries:
 *   alpha side: value when the side to play has already conceded -accrual
 *   beta side : value when the side to play has already secured +accrual
 *
 * An entry applies from its accrual down to the accrual of the next entry (excluded), the last one down to 1.
 *   bits 24-31: accrual (1 to 125)
 *   bits 16-23: rmob (encodeFromRmob)
 *   bit  15   : XTRA_TRACKS, the value is the accrual itself (-accrual for alpha, +accrual for beta)
 *   bits 0-10 : dto
 *   bits 32-47: hold, plies until the accrual is undone, with HOLD_WAITS (see Outcome in tbgen.c)
 *
 * Both lists start at accrual 125 and have strictly decreasing accruals, so the beta list starts where the accrual goes up again.
 * While solving, values which change are written to a log on disk (see tbxtra.h). Only flags are kept in memory: bit 11 of dto and of dtoBeta if alpha
 * and beta may have changed since they were last written, and bit 15 of dtoBeta if the position has extra data. If not, the value is path independent.
 */

#define XTRA_TRACKS 32768u
#define XTRA_HOLD_SHIFT 32 //of the hold in an entry
#define DTO_UNDONE_NEXT 2048u //in .dtoU files, bits 0-10 being the dto
#define DTO_WAITS 4096u //in .dtoU files, same as HOLD_WAITS
#define DTO_YIELDS 8192u //in .dtoU files, same as HOLD_YIELDS
#define HOLD_WAITS 32768 //with hold, if the side which benefits from the score can't force the end by itself
#define HOLD_YIELDS 16384 //with HOLD_WAITS, if the accrual can only be undone by letting the side which benefits force the end
#define HOLD_GIVES_UP 8192 //with HOLD_YIELDS, if this side can force the end before the accrual is undone
#define HOLD_MASK 8191
#define RESET_WAITS 32768 //with the distances of resets
#define XTRA_CHANGED 2048u
#define XTRA_PRESENT 32768u
#define XTRA_FIRST_ACCRUAL 125

/*
 * .xtraU file:
 *   XtraHeader
 *   uint64_t blockOffset[nBlocks]  rank of the first entry of each block of XTRA_BLOCK positions
 *   uint8_t  counts[nIndex]        number of entries, alpha and beta together
 *   uint64_t entries[nEntries]
 * nBlocks is nIndex / XTRA_BLOCK rounded up. If nEntries is 0, only the header is written.
 */

#define XTRA_MAGIC 0x41525458u //"XTRA"
#define XTRA_VERSION 5u //version 1 had distances of 0 for scores equal to the accrual
#define XTRA_BLOCK 64u

typedef struct XtraHeader
{
	uint32_t magic;
	uint32_t version;
	uint64_t nIndex;
	uint64_t nEntries;
} XtraHeader;


void initializePattern(SideWork* side, ThreadData* data, TBPattern* pattern);

void* threadInitializePattern(void* arg);

void* threadUpdateRMob(void* arg);

void updatePatternStatistics(SideWork* side);

void printFileStats(TBFile* file);

inline int8_t rMobFromEncode(uint8_t encode)
{
	return (int8_t) (-128 + (int16_t) encode);
}

inline uint8_t encodeFromRmob(int8_t rMob)
{
	return (uint8_t) (128 + (int16_t) rMob);
}

void printRmob(char* res, int8_t rMob);

void processPattern(SideWork sides[2], ThreadData* data[2]);

void* threadUpdateMatesStalemates(void* arg);

void* threadStartDistances(void* arg);

void* threadUpdateHold(void* arg);

void* threadSetStanding(void* arg);

void* threadUpdateDto(void* arg);

void* threadClearHold(void* arg);

void* threadRefineHold(void* arg);

void* threadSetYields(void* arg);

void* threadCompare(void* arg);

void* threadFinishDto(void* arg);

void* threadSet(void* arg);

void* threadSet2(void* arg);

void* threadSetAlphaBeta(void* arg);

void saveUncompressed(TBPattern* pattern); //scores and distances

void* threadSaveUncompressed(void* arg);

void* threadReadUncompressed(void* arg);

void loadDependencies(TBPattern* pattern);

void freeDependencies(TBPattern* pattern);

void* threadUpdateRmob(void* arg);

void* threadSetRmob(void* arg);

#endif /* TBGEN_H_ */
