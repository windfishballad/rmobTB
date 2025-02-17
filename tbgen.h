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

void prepareFolders();

void processFile(TBFile* file);

typedef struct ThreadData
{
	uint64_t firstIndex;
	uint64_t nIndices;
	uint64_t nLegal;
	uint64_t unset;
	uint64_t updated;
	TBPattern* pattern;
	TBPattern* otherSide;
	TBStats stats;
	int8_t rmobThreshold;
	uint16_t dtoThreshold;

} ThreadData;

typedef struct ThreadCopyData
{
	ThreadData* data1;
	ThreadData* data2;
} ThreadCopyData;

#endif /* TBGEN_H_ */

void initializePattern(ThreadData* data, TBPattern* pattern);

void* threadInitializePattern(void* arg);

void copyData(ThreadCopyData* data);

void* threadCopyData(void* arg);

void freeXtraData(ThreadData* data);

void* threadFreeXtraData(void* arg);

void updatePatternStatistics(ThreadData* data);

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

void processPattern(ThreadData* data[2]);

void* threadUpdateMatesStalemates(void* arg);
