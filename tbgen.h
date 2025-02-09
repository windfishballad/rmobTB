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

void ProcessFile(TBFile* file);

typedef struct ThreadData
{
	uint64_t firstIndex;
	uint64_t nIndices;
	uint64_t nLegal;
	uint64_t unset;
	uint64_t updated;
	TBPattern* pattern;
	TBStats stats;
} ThreadData;


#endif /* TBGEN_H_ */

void initializePattern(ThreadData* data, TBPattern* pattern);

void* threadInitializePattern(void* arg);
