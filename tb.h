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

extern uint64_t UPRIGHTTRIANGLE, UPLEFTTRIANGLE, DOWNLEFTTRIANGLE, DOWNRIGHTTRIANGLE, SHALLOW_UPRIGHT_TRIANGLE, SHALLOW_DOWNLEFT_TRIANGLE;

extern const char mapping[6];

extern int inverseMapping[256];

extern uint32_t *combinatorialMappings2, *combinatorialMappings3, *combinatorialMappings4;
extern uint32_t *inverseCombinatorialMappings2, *inverseCombinatorialMappings3, *inverseCombinatorialMappings4;

extern uint32_t* genericCombinatorials[5][65];
extern uint32_t* genericCombinatorialsInverse[5][65];
extern uint32_t combinatorialCoefficients[5][65];

extern int totalPawnful[5], totalPawnless[5], totalPawnfulFiles[5], totalPawnlessFiles[5];

extern uint32_t* pawnPatterns[4][3][21]; //pawnPatterns per number of pawns, number of pawns for Black, sum of ranks
extern uint32_t pawnPatternsSize[4][3][21];
extern uint32_t* pawnPatternsInverse[4][3][21];
extern uint8_t pawnPatternsBits[4][3][21];

extern uint32_t* kingPatterns[2][6][2]; //for pawnless/pawnful; lead piece; side to play; 5 in case lead piece is not for side to play
extern uint32_t* kingPatternsInverse[2][6][2];
extern uint32_t kingPatternsSize[2][6][5]; //total and cumulative per occupation of the pawn region
extern uint8_t kingPatternsBits[2][6]; //number of bits needed per king pattern for fast indices

extern int nThreads;

typedef struct rMobScore
{
	uint16_t dto;
	int8_t rMob;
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
	int8_t data2[8];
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

uint32_t combinatorial(int k, int n);
uint32_t power(int k, int n);

typedef struct TBStats
{
	int8_t* rMobScores;
	uint64_t positionsPerScore;
	rMobScore* fullScores;
	uint64_t* positionsPerFullScore;
	char** sampleFenPerScore;
} TBStats;

typedef struct TBFile{
	uint8_t materialKey[2][5];
	uint8_t pawnful;
	uint8_t symmetric;
	char pattern[8];
	uint8_t cardinality;
	uint8_t blackCardinality;
	uint8_t leadPiece[2];
	uint64_t nSlowIndex[2][4]; //0, 1, 2 or 3 pieces placed in the pawn region
	uint64_t size[2];
	uint64_t nFastIndex;
	uint64_t nLegal[2];
	uint32_t* kingPatternIndex[2];
	uint32_t* inverseKingPatternIndex[2];
	uint64_t kingPatternSize[2][4];
	TBStats stats[2];
	int* patternKeys;
	uint8_t nPatterns;
	uint64_t cumResets[2];
	uint64_t cumNonResets[2];
	uint8_t maxLegal[2];

} TBFile;


extern TBFile* TBFiles[32768];

extern TBFile** pawnfulFiles[5];
extern TBFile** pawnlessFiles[5];

typedef struct TBPattern {
	uint8_t materialKey[2][5];
	uint8_t pawnful;
	int8_t sumOfRanks;
	uint8_t symmetric;
	uint8_t cardinality;
	uint8_t blackCardinality;
	char pattern[12];
	uint8_t sideToPlay;
	uint8_t leadPiece;
	uint64_t nIndex;
	uint64_t nLegal;
	uint32_t* kingPatternIndex;
	uint32_t* inverseKingPatternIndex;
	uint32_t* pawnPatternIndex;
	uint32_t* inversePawnPatternIndex;
	uint8_t kingPatternBits;
	uint8_t pawnPatternBits;
	uint64_t kingPatternMask;
	uint64_t pawnPatternMask;
	uint32_t kingPatternSize;
	uint32_t pawnPatternSize;
	uint64_t cumResets;
	uint64_t cumNonResets;
	uint8_t maxLegal;
	int fileKey;
	int touched;
} TBPattern;


extern TBPattern* TBPatterns[2097512];

extern TBPattern** pawnfuls[5];
extern TBPattern** pawnless[5];

inline int strongerOrEqual(uint8_t materialKeyWhite[5], uint8_t materialKeyBlack[5]) {
	uint8_t totalMaterialKeyWhite = 0, totalMaterialKeyBlack = 0;

	for(int i=0; i < 5; i++)
	{
		totalMaterialKeyWhite += materialKeyWhite[i];
		totalMaterialKeyBlack += materialKeyBlack[i];
	}

	if(totalMaterialKeyWhite > totalMaterialKeyBlack)
		return 1;

	if(totalMaterialKeyWhite < totalMaterialKeyBlack)
			return 0;

	for(int i=4;i>=0; i--)
	{
		if(materialKeyBlack[i] > materialKeyWhite[i])
			return 0;
		if(materialKeyWhite[i] > materialKeyBlack[i])
			return 1;
	}

	return 1;
}


void initInverseMapping();


int TBKey(Board* b, int* flip);

int FileKey(Board* b);

void initRegions();

void completeTBPattern(TBPattern* res);

void completeTBFile(TBFile* res);

void printMaterialPattern(char* res, uint8_t materialKey[2][5], int8_t sumOfRanks, uint8_t sideToPlay);

void printMaterialPattern2(char* res, uint8_t materialKey[2][5]);

int enumerateTBPatterns(TBPattern* res, int cardinality);

void initCombinatorials();

void initCombinatorialsProbeOnly(int inverseOnly);

int createCombinatorials(int k,int n, int offset, uint32_t base, uint32_t tail, uint32_t depth, int level, int inverseOnly);

int materialKeyIndex(const uint8_t materialKey[2][5], int8_t sumOfRanks, uint8_t sideToPlay);

int materialKeyIndex2(const uint8_t materialKey[2][5]);

void materialKeyIndexInverse(char* res, int index);

void strToMaterialKey(char* str, uint8_t materialKey[2][5]);

uint64_t fileSize(TBPattern* pattern);

void fillSlowIndexStructure(TBFile* file);

void initPatterns();

void generateKvK();

uint64_t boardToIndexPawnful(Board* b, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)));

uint64_t boardToIndexPawnless(Board* b, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)));

uint64_t boardToSlowIndexPawnful(Board* b, TBFile* file, uint64_t (*boardToIndexGeneric) (Board*, TBFile*, int (*)(int)));

uint64_t boardToSlowIndexPawnless(Board* b, TBFile* file, uint64_t (*boardToIndexGeneric) (Board*, TBFile*, int (*)(int)));

int indexToBoard(uint64_t index, Board* board, TBPattern* pattern, int safe);

int slowIndexToBoard(uint64_t index, Board* board, TBFile* file);

uint64_t boardToIndex(Board* board, TBPattern* pattern, int (*symmetry)(int));

uint64_t boardToSlowIndex(Board* board, TBFile* file, int (*symmetry)(int));

void materialKeyIndexInverse(char* res, int index);

void countLegalPositions(TBPattern* pattern);

void countLegalPositions2(TBFile* file);

void countLegalPositions3(TBFile* file);

struct threadCountLegalPositionsArguments{
	uint64_t startIndex;
	uint64_t nPositions;
	TBPattern* pattern;
	uint64_t nLegal;
	uint64_t seed;
	int* dependencies;
	int* hitDependencies;
	int nDependencies;
	uint8_t* goodIndex;
	uint64_t cumResets;
	uint64_t cumNonResets;
	uint8_t maxLegal;
};

struct threadCountLegalPositions2Arguments{
	uint64_t startIndex;
	uint64_t nPositions;
	TBFile* file;
	uint64_t nLegal[2];
	uint64_t seed;
};

void* threadCountLegalPositions(void* arg);

void* threadCheckStability(void* arg);

void* threadCountLegalPositions2(void* arg);

void* threadPrintLegalPositions(void* arg);

void* threadPrintLegalPositions2(void* arg);

void fillKingPatterns();

void fillKingPatterns2(int type, uint64_t whiteKingSquares, uint64_t blackKingSquares, uint64_t leadPieceSquares, uint32_t* tempKingPatterns[][6][2], uint32_t* tempKingPatternsInverse[][6][2], uint32_t otherKingPatternsSize[][6][5]);

void fillPawnPatterns();

uint64_t (*symmetryPawnful(int s))(uint64_t);

uint64_t (*symmetryPawnless(int s))(uint64_t);

inline int isSymmetric(const uint8_t materialKey[2][5])
{
	for(int k=0; k<5; k++)
		if(materialKey[0][k] != materialKey[1][k])
			return 0;

	return 1;
}

int dependencies(TBPattern* pattern, int* keys);



#endif /* TB_H_ */
