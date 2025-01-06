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
extern uint64_t PAWN_REGION;

extern uint64_t UPRIGHTTRIANGLE, UPLEFTTRIANGLE, DOWNLEFTTRIANGLE, DOWNRIGHTTRIANGLE;

extern const char mapping[6];

extern int inverseMapping[256];

extern uint32_t combinatorialMappings2[2048], combinatorialMapping3[65536], combinatorialMappings4[1048576];
extern uint32_t inverseCombinatorialMappings2[4096], inverseCombinatorialMappings3[262144], inverseCombinatorialMappings4[16777216];

extern uint32_t* genericCombinatorials[5][65];
extern uint32_t* genericCombinatorialsInverse[5][65];
extern uint32_t combinatorialCoefficients[5][65];

extern int totalPawnful[5], totalPawnless[5];

extern int nThreads;


typedef struct TBEntry { //struct for a TBEntry in RAM
	uint64_t data1;
	uint32_t data2;
	//36 bits for fast index; 24 bits for rmob results (3*8), 36 bits for dto (3*12);
} TBEntry;

int combinatorial(int k, int n);
int power(int k, int n);

inline uint64_t getFastIndex(TBEntry* entry)
{
	return (entry->data1 & 0xFFFFFFFFF);
}
inline void setFastIndex(uint64_t index, TBEntry* entry)
{
	entry->data1 &= (~ (uint64_t) 0xFFFFFFFFF);
	entry->data1 |= index;
}

inline char getRmobResult(TBEntry* entry, int index)
{
	uint8_t bits = (uint8_t) (entry->data1 >> (36+8*index))&((uint64_t) 0xFF);
	return *( (char*) &bits);
}
inline void setRmobResult(TBEntry* entry, int index, char rmob)
{
	uint8_t bits = *((uint8_t*) &rmob);
	entry->data1 &= ~(((uint64_t) 0xFF) << (36+8*index));
	entry->data1 |= ((uint64_t) bits) << (36+8*index);
}

inline uint16_t getDTO(TBEntry* entry, int index)
{
	if(index == 0)

		return (uint16_t) ((entry->data1 >> 60) | ((entry->data2 & ((uint64_t) 0xFF)) << 4));
	else
		return (uint16_t) ((entry->data2) >> (8 + 12*index)) & ((uint64_t) 0xFFF);
}

inline void setDTO(TBEntry* entry, int index, uint16_t dto)
{
	if(index == 0)
	{
		uint64_t data1bits = (uint64_t) (dto & (uint16_t) 0xF);
		uint32_t data2bits = (uint32_t) ((dto >> 4));
		entry->data1 &= ~(((uint64_t) 0xF) << 60);
		entry->data1 |= data1bits << 60;
		entry->data2 &= ~((uint32_t) 0xFF);
		entry->data2 |= data2bits;
	}
	else
	{
		entry->data2 &= ~(((uint32_t) 0xFF) << (4+12*index));
		entry->data2 |= ((uint32_t) dto) << (4*12*index);
	}
}



typedef struct SlowIndexStructure {
	uint64_t nSlowIndex;
	uint64_t nSmallTriangle;
	uint64_t nRay;
	uint64_t nKingOnRim;
	uint64_t nKingInMiddle;
} SlowIndexStructure;

typedef struct TBPattern {
	char materialKey[2][5];
	char pawnful;
	char symmetric;
	char cardinality;
	char blackCardinality;
	char pattern[8];
	uint64_t nIndex;
	uint64_t nLegalWhiteToPlay;
	uint64_t nLegal;
	SlowIndexStructure nSlow;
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

int createCombinatorials(int k,int n, int offset, uint32_t base, uint32_t tail, uint32_t depth, int level);

int materialKeyIndex(const char materialKey[2][5]);

void reverseMaterialKeyIndex(int key, TBPattern* pattern);

void strToMaterialKey(char* str, char materialKey[2][5]);

uint64_t fileSize(TBPattern* pattern);

void fillSlowIndexStructure(TBPattern* pattern);

void initPatterns();

void generateKvK();

uint64_t boardToIndexPawnful(Board* b, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)));

uint64_t boardToIndexPawnless(Board* b, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)));

uint64_t boardToSlowIndexPawnfulGeneric(Board* b, TBPattern* pattern, int (*symmetry)(int));

uint64_t boardToSlowIndexPawnlessGeneric(Board* b, TBPattern* pattern, int (*symmetry)(int));

uint64_t boardToIndexPawnfulGeneric(Board* b, TBPattern* pattern,  int (*symmetry)(int));

uint64_t boardToIndexPawnlessGeneric(Board* b, TBPattern* pattern, int (*symmetry)(int));

int indexToBoardPawnful(uint64_t index, Board* b, TBPattern* pattern); //return 1 if pos is legal

int indexToBoardPawnless(uint64_t index, Board* b, TBPattern* pattern); //return 1 if pos is legal

void safeIndexToBoardPawnful(uint64_t index, Board* b, TBPattern* pattern); //index is guaranteed legal already

void safeIndexToBoardPawnless(uint64_t index, Board* b, TBPattern* pattern); //index is guaranteed legal already

void materialKeyIndexInverse(char* res, int index);

void countLegalPositions(TBPattern* pattern);

struct threadCountLegalPositionsArguments{
	uint64_t startIndex;
	uint64_t nPositions;
	TBPattern* pattern;
	uint64_t nLegal;
	uint64_t nLegalWhiteToPlay;
};

void* threadCountLegalPositionsPawnless(void* arg);

void* threadCountLegalPositionsPawnful(void* arg);

void* threadPrintLegalPositionsPawnless(void* arg);

void* threadPrintLegalPositionsPawnful(void* arg);





#endif /* TB_H_ */
