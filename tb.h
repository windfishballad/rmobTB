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

extern uint32_t* pawnPatterns[4][3][21]; //pawnPatterns per number of pawns, number of pawns for Black, sum of ranks
extern uint32_t pawnPatternSizes[4][3][21];
extern uint64_t* pawnPatternInverse[4][3][21];

extern uint32_t* kingPatterns[2][5]; //for pawnless/pawnful; lead piece
extern uint32_t* kingPatternsInverse[2][5];
extern uint32_t kingPatternsSize[2][5];

extern int nThreads;

typedef struct rMobScore
{
	uint16_t dto;
	char rMob;
} rMobScore;

inline int greaterOrEqual(rMobScore score1, rMobScore score2) //score1 >= score2
{
	if(score1.rMob > score2.rMob)
		return 1;
	if(score2.rMob < score1.rMob)
		return 0;
	if(score1.rMob > 0)
		return score1.dto <= score2.dto;
	else
		return score1.dto > score2.dto;
}

typedef struct TBEntry { //struct for a TBEntry in RAM. One entry for 8 nodes for efficiency due to padding.
	uint64_t data[8];
	uint8_t data2[8];
	//24 bits for rmob results (3*8) at g1.0 accrual, -g1.0 accrual, natural accrual; 36 bits (3*12) for dto at g1.0 accrual, -g1.0 accrual, natural accrual. 3 bits for already set, 1 bit for legal, 8 bits for number of legal moves.
} TBEntry;

inline rMobScore getRmob(int index, int context, TBEntry* entry)
{
	rMobScore res;

	uint64_t rMob = (entry->data[index] >> ( 8 * context)) & 0xFF;
	uint64_t dto = (entry->data[index] >> (24 + 12 * context)) & 0xFFF;
	memcpy(&(res.rMob), &rMob, 1);
	memcpy(&(res.dto), &dto, 2);

	return res;
}

inline void setRmob(int index, int context, rMobScore score, TBEntry* entry)
{

	entry->data[index] &= ~(0xFF << ( 8 * context)) | (0xFFF << (24 + 12 * context));
	entry->data[index] |= ((uint64_t) score.dto) << (24 + 12 * context);
	uint64_t rMob;
	memcpy(&rMob, &(score.rMob), 1);
	entry->data[index] |= rMob << (8 * context);
}

inline int isLegal(int index, TBEntry* entry)
{
	return entry->data[index] >> 63;
}

inline void setLegal(int index, uint64_t legal, TBEntry* entry)
{
	entry->data[index] &= ~(((uint64_t) 1) << 63);
	entry->data[index] |= legal << 63;
}

inline int isSet(int index, int context, TBEntry* entry)
{
	return (entry->data[index]  >> (60 + context)) & 1;
}

inline void setSet(int index, uint64_t context, int set, TBEntry* entry)
{
	entry->data[index] &= ~(1 << (60 + context));
	entry->data[index] |= set << (60 + context);
}

inline uint8_t getNmoves(int index, TBEntry* entry)
{
	return entry->data2[index];
}

inline void setNmoves(int index, uint8_t nMoves, TBEntry* entry)
{
	entry->data2[index] = nMoves;
}

int combinatorial(int k, int n);
int power(int k, int n);





typedef struct TBPattern {
	char materialKey[2][5];
	char pawnful;
	char sumOfRanks;
	char symmetric;
	char cardinality;
	char blackCardinality;
	char pattern[12];
	char sideToPlay;
	char leadPiece;
	char pawnPatternIndex;
	uint64_t nIndex;
	uint64_t nSlowIndex;
	uint64_t nLegal;
} TBPattern;

extern TBPattern* TBPatterns[2097512];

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

void printMaterialPattern(char* res, char materialKey[2][5], char sumOfRanks, char sideToPlay);

int enumerateTBPatterns(TBPattern* res, int cardinality);

void initCombinatorials();

int createCombinatorials(int k,int n, int offset, uint32_t base, uint32_t tail, uint32_t depth, int level);

int materialKeyIndex(const char materialKey[2][5], char sumOfRanks, char sideToPlay);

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
};

void* threadCountLegalPositionsPawnless(void* arg);

void* threadCountLegalPositionsPawnful(void* arg);

void* threadPrintLegalPositionsPawnless(void* arg);

void* threadPrintLegalPositionsPawnful(void* arg);

void fillKingPatterns();

void fillPawnPatterns();


#endif /* TB_H_ */
