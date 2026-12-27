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
#include "movegen.h"

extern const uint64_t RIGHT_HALF, FIRST_OCTANT, FIRST_RAY;
extern const uint64_t ANTIDIAGONAL;

extern const char mapping[6];

extern int inverseMapping[256];

extern int totalPawnful[5], totalPawnless[5], totalPawnfulFiles[5], totalPawnlessFiles[5];

typedef struct TBGenData
{
	uint64_t SECOND_OCTANT;
	uint64_t THIRD_OCTANT;
	uint64_t FOURTH_OCTANT;
	uint64_t FIFTH_OCTANT;
	uint64_t SIXTH_OCTANT;
	uint64_t SEVENTH_OCTANT;
	uint64_t EIGHTH_OCTANT;
	uint64_t SECOND_RAY;
	uint64_t THIRD_RAY;
	uint64_t FOURTH_RAY;
	uint64_t UPRIGHTTRIANGLE;
	uint64_t UPLEFTTRIANGLE;
	uint64_t DOWNLEFTTRIANGLE;
	uint64_t DOWNRIGHTTRIANGLE;
	uint64_t SHALLOW_UPRIGHT_TRIANGLE;
	uint64_t SHALLOW_DOWNLEFT_TRIANGLE;
	uint64_t SHALLOW_DOWNRIGHT_TRIANGLE;
	uint64_t SHALLOW_UPLEFT_TRIANGLE;
	uint64_t PAWN_REGION;
	uint32_t* pawnPatterns[4][3][21]; //pawnPatterns per number of pawns, number of pawns for Black, sum of ranks
	uint32_t pawnPatternsSize[4][3][21];
	uint32_t* pawnPatternsInverse[4][3][21];
	uint8_t pawnPatternsBits[4][3][21];
	uint32_t* kingPatterns[2][6][2]; //for pawnless/pawnful; lead piece
	uint32_t* kingPatternsInverse[2][6][2];
	uint32_t kingPatternsSize[2][6][5]; //cumulative per occupation of the pawn region
	uint8_t kingPatternsBits[2][6]; //number of bits needed per king pattern for fast indices
	uint32_t* combinatorialMappings2;
	uint32_t* combinatorialMappings3;
	uint32_t* combinatorialMappings4;
	uint32_t* inverseCombinatorialMappings2, *inverseCombinatorialMappings3, *inverseCombinatorialMappings4;
	uint32_t* genericCombinatorials[5][65];
	uint32_t* genericCombinatorialsInverse[5][65];
	uint32_t combinatorialCoefficients[5][65];
} TBGenData;

extern TBGenData** tbgenData;

extern int maxCardinality;


uint32_t combinatorial(int k, int n);
uint32_t power(int k, int n);

typedef struct TBStats
{
	uint64_t positionsPerScore[256];
	uint64_t positionsPerFullScore[256][2048];
	uint16_t longestPerScore[256];
	char longestFenPerScore[256][100];
	uint8_t maxStatus;
	char maxStatusFen[100];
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
	int* patternKeys;
	uint8_t nPatterns;
	uint64_t cumResets[2];
	uint64_t cumNonResets[2];
	uint8_t maxLegal[2];
	TBStats* stats[2];
	MovegenData* movegenData;
	TBGenData* tbgenData;
	struct TBFile* copies[32];

} TBFile;


extern TBFile* TBFiles[32768];

extern TBFile** pawnfulFiles[5];
extern TBFile** pawnlessFiles[5];

typedef struct PreviousValues
{
	uint16_t dto, dtoBeta, hold, holdBeta;
	int8_t rmob, rmobBeta;
} PreviousValues;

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

	int8_t* rmobData; //one per index from -126 (-0.0) to 126(+G0.0); -128 means illegal, 0 "real draw) which starts at G63.0. It is an alpha
					  //at the accrual being processed

	uint8_t* marks; //positions which have to be computed again, see tbgen.c

	uint8_t* accrual; //7 bits for the accrual, 8th bit indicates position is set

	uint16_t* dto; //11 bits the dto, 1 bit for the alpha having changed since the last extra data. See tbgen.h
	int8_t* rmobBeta; //beta for the current accrual being processed
	uint16_t* dtoBeta; //beta for the current accrual being processed (11 bits), 1 bit for having changed, 1 bit for extra data being present
	int8_t* resetRmob; //best score after a reset, -128 if there is none
	uint16_t* resetDtoA; //distances of the resets with that score, see addReset in tbgen.c
	uint16_t* resetDtoB;
	struct PreviousValues* previous; //for the previous accrual
	uint16_t* hold; //plies until the accrual is undone, for the alpha of the accrual being processed. See isBetterOutcome in tbgen.c
	uint16_t* holdBeta; //same for the beta
	TBStats* stats;
	MovegenData* movegenData;
	TBGenData* tbgenData;
	struct TBPattern* copies[32];
} TBPattern;


extern TBPattern* TBPatterns[2097152];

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
	int core;
	int numaNode;
};

struct threadCountLegalPositions2Arguments{
	uint64_t startIndex;
	uint64_t nPositions;
	TBFile* file;
	uint64_t nLegal[2];
	uint64_t seed;
	int core;
};

void* threadCountLegalPositions(void* arg);

void* threadCheckStability(void* arg);

void* threadCountLegalPositions2(void* arg);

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
