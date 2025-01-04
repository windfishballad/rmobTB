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

#include "types.h"
#include "board.h"

extern const uint64_t half[2];

extern const uint64_t octant[8];

extern const uint64_t diagonals[2];

extern const uint64_t triangles[2];

extern const uint64_t pawnRegion;

extern const char mapping[6];

extern int inverseMapping[256];

extern uint32_t combinatorialMappings2[2048], combinatorialMapping3[65536], combinatorialMappings4[1048576];





typedef struct TBEntry {
	char rMobScore[3]; //rMobScore of position - reached as reset, with G0.75 accrual, with -G0.75 accrual. 127 = G0.0, -127=-G0.0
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
} TBPattern;

extern TBPattern TBPatterns[32768];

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

void completeTBPattern(TBPattern* res);

void printMaterialPattern(char* res, char materialKey[2][5]);

int materialKey(char materialKey[2][5]);

int enumerateTBPatterns(TBPattern* res, int cardinality);

void initCombinatorials();

int materialKeyIndex(const char materialKey[2][5]);

void reverseMaterialKeyIndex(int key, TBPattern* pattern);

uint64_t fileSize(TBPattern* pattern);

uint64_t fileSize2(TBPattern* pattern);

void initPatterns();




#endif /* TB_H_ */
