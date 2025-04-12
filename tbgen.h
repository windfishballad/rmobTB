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
extern char tempDtoPath[1000];
extern char tempDtoPath[1000];
extern char tempXtraPath[1000];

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
	int8_t accrual;
	uint64_t xtraDataSize;
	int core;
	int numaNode;

} ThreadData;


typedef struct ThreadWriteData
{
	FILE* file;
	char* buffer;
	uint64_t size;
} ThreadWriteData;

#endif /* TBGEN_H_ */

void initializePattern(ThreadData* data, TBPattern* pattern);

void* threadInitializePattern(void* arg);

void freeXtraData(ThreadData* data);

void* threadAllocateXtraData(void* arg);

void* threadFreeXtraData(void* arg);

void* threadUpdateRMob(void* arg);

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

void* threadSet(void* arg);

void* threadSet2(void* arg);

void* threadSetAlphaBeta(void* arg);

void saveUncompressed(TBPattern* pattern); //behavior = 0 saves everything, behavior = 1 only saves xtraData (assumes rmobData/dto kepts in RAM)

void* threadSaveUncompressed(void* arg);

void* threadReadUncompressed(void* arg);

void saveCompressed(TBFile* file);

void loadDependencies(TBPattern* pattern);

void freeDependencies(TBPattern* pattern);

void* threadAllocateXtraData(void* arg);

void* threadUpdateRmob(void* arg);

void* threadSetRmob(void* arg);

