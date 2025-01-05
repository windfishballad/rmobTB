/*
 * tbentry.h
 *
 *  Created on: Nov 11, 2024
 *      Author: windfishballad
 */

#ifndef TB_H_
#define TB_H_

#include <stdint.h>
#include <stdlib.h>
#include <pthread.h>

#include "types.h"
#include "board.h"

extern const uint64_t RIGHT_HALF, FIRST_OCTANT, FIRST_RAY;
extern uint64_t SECOND_OCTANT, THIRD_OCTANT, FOURTH_OCTANT, FIFTH_OCTANT, SIXTH_OCTANT, SEVENTH_OCTANT, EIGHTH_OCTANT;
extern uint64_t SECOND_RAY, THIRD_RAY, FOURTH_RAY;
extern const uint64_t ANTIDIAGONAL;

extern uint64_t UPRIGHTTRIANGLE, UPLEFTTRIANGLE, DOWNLEFTTRIANGLE, DOWNRIGHTTRIANGLE;

extern const char mapping[6];

extern int inverseMapping[256];

extern uint32_t combinatorialMappings2[2048], combinatorialMapping3[65536], combinatorialMappings4[1048576];
extern uint32_t inverseCombinatorialMappings2[4096], inverseCombinatorialMappings3[262144], inverseCombinatorialMappings4[16777216];

extern int totalPawnful[5], totalPawnless[5];

extern int nThreads;


typedef struct TBEntry {
	char rMobScore[3]; //rMobScore of position - reached as reset, with G1.0 accrual, with -G1.0 accrual. 127 = G0.0, -127=-G0.0
	//rMobScore[0] = -128 for illegal positions
	uint8_t dto[3]; //distance to objective for each of the objectives
} TBEntry;


typedef struct TBPattern {
	char materialKey[2][5];
	char pawnful;
	char symmetric;
	char cardinality;
	char blackCardinality;
	char pattern[8];
	uint64_t nIndex;
	uint64_t nIndexSlow;
	uint64_t nLegal;
} TBPattern;

extern TBPattern TBPatterns[32768];

extern TBPattern** pawnfuls[5];
extern TBPattern** pawnless[5];

inline int strongerOrEqual(char materialKeyWhite[5], char materialKeyBlack[5]) {
	for(int i=4;i>0; i--)
	{
		if(materialKeyBlack[i] > materialKeyWhite[i])
			return 0;
		if(materialKeyWhite[i] > materialKeyBlack[i])
			return 1;
	}

	return 1;
}


void initInverseMapping();


void materialPattern(TBPattern* res, Board* b);

int TBKey(Board* b);

void completeTBPattern(TBPattern* res);

void printMaterialPattern(char* res, char materialKey[2][5]);

int enumerateTBPatterns(TBPattern* res, int cardinality);

void initCombinatorials();

int materialKeyIndex(const char materialKey[2][5]);

void reverseMaterialKeyIndex(int key, TBPattern* pattern);

uint64_t fileSize(TBPattern* pattern);

uint64_t fileSize2(TBPattern* pattern);

void initPatterns();

void generateKvK();

uint64_t boardToIndexPawnful(Board* b, TBPattern* pattern);

uint64_t boardToIndexPawnless(Board *b, TBPattern* pattern);

uint64_t boardToIndexPawnfulGeneric(Board* b, TBPattern* pattern,  int (*symmetry)(int));

uint64_t boardToIndexPawnlessGeneric(Board* b, TBPattern* pattern, int (*symmetry)(int));

int indexToBoardPawnful(uint64_t index, Board* b, TBPattern* pattern);

int indexToBoardPawnless(uint64_t index, Board* b, TBPattern* pattern); //return 1 if pos is legal

void materialKeyIndexInverse(char* res, int index);

void countLegalPositions(TBPattern* pattern);

struct threadCountLegalPositionsArguments{
	uint64_t startIndex;
	uint64_t nPositions;
	TBPattern* pattern;
};

void* threadCountLegalPositionsPawnless(void* arg);

uint64_t threadCountLegalPositionsPawnful(uint64_t startIndex, uint64_t nPositions, TBPattern* pattern);


#endif /* TB_H_ */
