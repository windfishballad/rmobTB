/*
 * tb.c
 *
 *  Created on: Dec 25, 2024
 *      Author: david
 */

#define _GNU_SOURCE

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sched.h>
#include <numa.h>
#include <sys/mman.h>

#include "board.h"
#include "uci.h"
#include "tb.h"
#include "types.h"
#include "movegen.h"

const char mapping[6] = {'K', 'P', 'N', 'B', 'R', 'Q'};

const uint64_t fifteen = 15;

const uint64_t RIGHT_HALF = (fifteen << 4) + (fifteen << 12) + (fifteen << 20) + (fifteen << 28) + (fifteen << 36) + (fifteen << 44) + (fifteen << 52)+ (fifteen << 60);

const uint64_t FIRST_OCTANT = (16+32+64) + ((16+32)<<8)+(16 << 16);

const uint64_t ANTIDIAGONAL = ((uint64_t) 128) + (64 << 8) + (32 << 16) + (16 << 24) + (((uint64_t) 8) << 32) + (((uint64_t) 4) << 40) + (((uint64_t) 2) << 48) + (((uint64_t) 1) << 56);

const uint64_t DIAGONAL = ((uint64_t) 1) + (2 << 8) + (4 << 16) + (8 << 24) + (((uint64_t) 16) << 32) + (((uint64_t) 32) << 40) + (((uint64_t) 64) << 48) + (((uint64_t) 128) << 56);

const uint64_t FIRST_RAY = 128 + (64 << 8) + (32 << 16) + (16 << 24);

TBGenData** tbgenData;

int maxCardinality;

int inverseMapping[256];

TBPattern* TBPatterns[2097152];

TBFile* TBFiles[32768];

TBPattern** pawnfuls[5];
TBPattern** pawnless[5];

TBFile** pawnfulFiles[5];
TBFile** pawnlessFiles[5];

int totalPawnful[5], totalPawnless[5], totalPawnfulFiles[5], totalPawnlessFiles[5];

void initRegions()
{
	tbgenData[thisNode]->SECOND_OCTANT = bbFlipAntiDiag(FIRST_OCTANT);
	tbgenData[thisNode]->THIRD_OCTANT = bbFlipVertical(tbgenData[thisNode]->SECOND_OCTANT);
	tbgenData[thisNode]->FOURTH_OCTANT = bbFlipVertical(FIRST_OCTANT);
	tbgenData[thisNode]->FIFTH_OCTANT = bbFlipHorizontal(tbgenData[thisNode]->FOURTH_OCTANT);
	tbgenData[thisNode]->SIXTH_OCTANT = bbFlipHorizontal(tbgenData[thisNode]->THIRD_OCTANT);
	tbgenData[thisNode]->SEVENTH_OCTANT = bbFlipHorizontal(tbgenData[thisNode]->SECOND_OCTANT);
	tbgenData[thisNode]->EIGHTH_OCTANT = bbFlipHorizontal(FIRST_OCTANT);
	tbgenData[thisNode]->SECOND_RAY = bbFlipVertical(FIRST_RAY);
	tbgenData[thisNode]->THIRD_RAY = bbFlipHorizontal(tbgenData[thisNode]->SECOND_RAY);
	tbgenData[thisNode]->FOURTH_RAY = bbFlipVertical(tbgenData[thisNode]->THIRD_RAY);
	tbgenData[thisNode]->UPRIGHTTRIANGLE = ANTIDIAGONAL | tbgenData[thisNode]->SECOND_OCTANT | tbgenData[thisNode]->THIRD_OCTANT | tbgenData[thisNode]->FOURTH_OCTANT | tbgenData[thisNode]->FIFTH_OCTANT | tbgenData[thisNode]->SECOND_RAY;
	tbgenData[thisNode]->UPLEFTTRIANGLE = bbFlipHorizontal(tbgenData[thisNode]->UPRIGHTTRIANGLE);
	tbgenData[thisNode]->DOWNLEFTTRIANGLE = bbFlipVertical(tbgenData[thisNode]->UPLEFTTRIANGLE);
	tbgenData[thisNode]->DOWNRIGHTTRIANGLE = bbFlipVertical(tbgenData[thisNode]->UPRIGHTTRIANGLE);
	tbgenData[thisNode]->PAWN_REGION = RANK_BB[1] | RANK_BB[2] | RANK_BB[3] | RANK_BB[4] | RANK_BB[5] | RANK_BB[6];
	tbgenData[thisNode]->SHALLOW_UPRIGHT_TRIANGLE = tbgenData[thisNode]->UPRIGHTTRIANGLE & (~ ANTIDIAGONAL);
	tbgenData[thisNode]->SHALLOW_DOWNLEFT_TRIANGLE = tbgenData[thisNode]->DOWNLEFTTRIANGLE & (~ ANTIDIAGONAL);
	tbgenData[thisNode]->SHALLOW_UPLEFT_TRIANGLE = tbgenData[thisNode]->UPLEFTTRIANGLE & (~ DIAGONAL);
	tbgenData[thisNode]->SHALLOW_DOWNRIGHT_TRIANGLE = tbgenData[thisNode]->DOWNRIGHTTRIANGLE & (~ DIAGONAL);
}

void initPatterns()
{
	uint8_t whiteMaterialPatterns[2000][5];
	uint8_t blackMaterialPatterns[2000][5];
	uint8_t materialPattern[2][5];

	for(int cardinality =2; cardinality < 7; cardinality++)
	{
		int nPieces = cardinality -2;
		totalPawnful[nPieces]=0;
		totalPawnless[nPieces]=0;
		totalPawnfulFiles[nPieces]=0;
		totalPawnlessFiles[nPieces]=0;

		pawnfuls[nPieces] = (TBPattern**) malloc(sizeof(TBPattern*));
		pawnless[nPieces] = (TBPattern**) malloc(sizeof(TBPattern*));
		pawnfulFiles[nPieces] = (TBFile**) malloc(sizeof(TBFile*));
		pawnlessFiles[nPieces] = (TBFile**) malloc(sizeof(TBFile*));


		for(int i=0;i<=nPieces>>1;i++)
		{
			int totalBlack = sumsTo(i, 5, 5, 0, (uint8_t*) blackMaterialPatterns);
			int totalWhite = sumsTo(nPieces - i, 5, 5, 0, (uint8_t*) whiteMaterialPatterns);
			for(int j=0; j< totalBlack; j++)
			{
				for(int k=0; k < totalWhite; k++)
				{
					if((i< nPieces-i ) || strongerOrEqual(whiteMaterialPatterns[k], blackMaterialPatterns[j]))
					{
						memcpy(&materialPattern[0],whiteMaterialPatterns[k], 5*sizeof(uint8_t));
						memcpy(&materialPattern[1],blackMaterialPatterns[j], 5*sizeof(uint8_t));
						int fileKey = materialKeyIndex2(materialPattern);
						TBFiles[fileKey] = (TBFile*) malloc(sizeof(TBFile));
						memcpy(&(TBFiles[fileKey]->materialKey[0]), &materialPattern[0], 10*sizeof(uint8_t));
						completeTBFile(TBFiles[fileKey]);
						if(TBFiles[fileKey]->pawnful)
						{
							totalPawnfulFiles[nPieces]+=1;
							pawnfulFiles[nPieces] = (TBFile**) realloc(pawnfulFiles[nPieces], (totalPawnfulFiles[nPieces]) * sizeof(TBFile*));
							*(pawnfulFiles[nPieces] + totalPawnfulFiles[nPieces]-1) = TBFiles[fileKey];
						}
						else
						{
							totalPawnlessFiles[nPieces]+=1;
							pawnlessFiles[nPieces] = (TBFile**) realloc(pawnlessFiles[nPieces], (totalPawnlessFiles[nPieces]) * sizeof(TBFile*));
							*(pawnlessFiles[nPieces] + totalPawnlessFiles[nPieces]-1) = TBFiles[fileKey];
						}

						char nPawns = whiteMaterialPatterns[k][0] + blackMaterialPatterns[j][0];

						TBFiles[fileKey]->nPatterns = (TBFiles[fileKey]->symmetric ? 1 : 2) * (5 * nPawns + 1);
						TBFiles[fileKey]->patternKeys = (int*) malloc(TBFiles[fileKey]->nPatterns * sizeof(int));
						int* ptr = TBFiles[fileKey]->patternKeys;
						for(char l= 5*nPawns; l >=0;  l--)
						{
							for(char us =0; us < 2; us++)
							{
								int key = materialKeyIndex(materialPattern, l - (nPawns ? 0 : 1), us);
								TBPattern pattern;
								memcpy(&(pattern.materialKey[0]), &materialPattern[0], 10*sizeof(uint8_t));
								pattern.sumOfRanks = l - (nPawns ? 0 : 1);
								pattern.sideToPlay = us;
								completeTBPattern(&pattern);
								TBPatterns[key] = (TBPattern*) malloc(sizeof(TBPattern));
								memcpy(TBPatterns[key], &pattern, sizeof(TBPattern));
								if((!pattern.symmetric) || (!pattern.sideToPlay))
								{
									(*ptr++) = key;
									if(TBPatterns[key]->pawnful)
									{
										totalPawnful[nPieces]+=1;
										pawnfuls[nPieces] = (TBPattern**) realloc(pawnfuls[nPieces], (totalPawnful[nPieces]) * sizeof(TBPattern*));
										*(pawnfuls[nPieces]+totalPawnful[nPieces]-1) = TBPatterns[key];
									}
									else
									{
										totalPawnless[nPieces]+=1;
										pawnless[nPieces] = (TBPattern**) realloc(pawnless[nPieces], (totalPawnless[nPieces]) * sizeof(TBPattern*));
										*(pawnless[nPieces]+totalPawnless[nPieces]-1) = TBPatterns[key];
									}
									TBFiles[fileKey]->nFastIndex += TBPatterns[key]->nIndex;
								}
								TBPatterns[key]->fileKey = fileKey;
							}
						}

					}
				}
			}
		}
	}




	fflush(stdout);
}

void initInverseMapping()
{
	inverseMapping['K']=0;
	inverseMapping['P']=1;
	inverseMapping['N']=2;
	inverseMapping['B']=3;
	inverseMapping['R']=4;
	inverseMapping['Q']=5;
}

uint32_t combinatorial(int k, int n)
{
	if(k==0)
		return 1;

	return (combinatorial(k-1,n-1)*n)/k;
}

uint32_t power(int k, int n)
{
	if(n==0)
		return 1;
	int res=power(k,n/2);
	return res*res*((n % 2) ? k : 1);
}

int createCombinatorials(int k,int n, int offset, uint32_t base, uint32_t tail, uint32_t depth, int level, int inverseOnly)
{
	if(level==1)
	{
		tbgenData[thisNode]->combinatorialCoefficients[k][n] = combinatorial(k,n);
		if(!inverseOnly)
			tbgenData[thisNode]->genericCombinatorials[k][n]=(uint32_t *) numa_alloc_local(tbgenData[thisNode]->combinatorialCoefficients[k][n]*sizeof(uint32_t));
		tbgenData[thisNode]->genericCombinatorialsInverse[k][n]=(uint32_t *) numa_alloc_local(power(n,k)*sizeof(uint32_t));
	}
	if(k==0)
	{
		if(!inverseOnly)
			tbgenData[thisNode]->genericCombinatorials[k][n][0] = 0;
		tbgenData[thisNode]->genericCombinatorialsInverse[k][n][0] = 0;
		return 1;
	}
	int m=offset;
	if(level==k)
	{
		for(int i=base; i<n; i++)
		{
			if(!inverseOnly)
				tbgenData[thisNode]->genericCombinatorials[k][n][m]=tail + depth*i;
			tbgenData[thisNode]->genericCombinatorialsInverse[k][n][tail + depth*i] = m;
			m++;
		}
	}
	else
	{
		for(int i=base; i<n; i++)
			m = createCombinatorials(k, n, m, i+1, tail + depth * i, depth * n, level+1, inverseOnly);
	}


	return m;

}

void initCombinatorials()
{
	int k=0;
	int l=0;
	int m=0;

	tbgenData[thisNode]->combinatorialMappings2 = (uint32_t*) numa_alloc_local(2048 * sizeof(uint32_t));
	tbgenData[thisNode]->combinatorialMappings3 = (uint32_t*) numa_alloc_local(65536 * sizeof(uint32_t));
	tbgenData[thisNode]->combinatorialMappings4 = (uint32_t*) numa_alloc_local(1048576 * sizeof(uint32_t));
	tbgenData[thisNode]->inverseCombinatorialMappings2 = (uint32_t*) numa_alloc_local(4096 * sizeof(uint32_t));
	tbgenData[thisNode]->inverseCombinatorialMappings3 = (uint32_t*) numa_alloc_local(262144 * sizeof(uint32_t));
	tbgenData[thisNode]->inverseCombinatorialMappings4 = (uint32_t*) numa_alloc_local(16777216 * sizeof(uint32_t));

	for(int i=0;i<64;i++)
		for(int j=i+1;j<64;j++)
		{
			tbgenData[thisNode]->combinatorialMappings2[k]=i+(j<<6);
			tbgenData[thisNode]->inverseCombinatorialMappings2[tbgenData[thisNode]->combinatorialMappings2[k]] = k;
			for(int n=j+1;n<64;n++)
			{
				tbgenData[thisNode]->combinatorialMappings3[l]=i+(j<<6)+(n<<12);
				tbgenData[thisNode]->inverseCombinatorialMappings3[tbgenData[thisNode]->combinatorialMappings3[l]] = l;
				for(int o=n+1; o<64; o++)
				{
					tbgenData[thisNode]->combinatorialMappings4[m]=i+(j<<6)+(n<<12)+(o<<18);
					tbgenData[thisNode]->inverseCombinatorialMappings4[tbgenData[thisNode]->combinatorialMappings4[m]]=m;
					m++;
				}
				l++;
			}
			k++;
		}


	initCombinatorialsProbeOnly(0);

}

void initCombinatorialsProbeOnly(int inverseOnly)
{

	createCombinatorials(0, 62, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 61, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 60, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 59, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 58, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 62, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 61, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 60, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 59, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 62, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 61, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 60, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(3, 62, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(3, 61, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(4, 62, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 48, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 47, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 46, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 45, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 44, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 43, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(0, 42, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 48, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 47, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 46, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 45, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 44, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(1, 43, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 48, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 47, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 46, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 45, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(2, 44, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(3, 48, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(3, 47, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(3, 46, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(3, 45, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(4, 48, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(4, 47, 0, 0, 0, 1, 1, inverseOnly);
	createCombinatorials(4, 46, 0, 0, 0, 1, 1, inverseOnly);

}




int TBKey(Board* b, int* flip)
{
	uint8_t materialKey[2][5];
	uint8_t sumOfRanks = -1;
	for(int i=0; i<2; i++)
	{
		for(int j=4; j>=0;j--)
		{
			materialKey[i][j] = (char) popcnt(b->pieces[j+1][i]);
		}
	}
	if(materialKey[0][0] + materialKey[1][0])
	{
		sumOfRanks = 0;
		for(int k=1;k<7; k++)
		{
				sumOfRanks += (uint8_t) ((k-1) * popcnt(b->pieces[1][0] & RANK_BB[k]));
				sumOfRanks += (uint8_t) ((6 - k) * popcnt(b->pieces[1][1] & RANK_BB[k]));
		}
	}

	if(isSymmetric(materialKey))
	{
		*flip = b->us;
		return materialKeyIndex(materialKey, sumOfRanks, 0);
	}

	if(strongerOrEqual(materialKey[0],materialKey[1]))
	{
		*flip = 0;
		return materialKeyIndex(materialKey, sumOfRanks, b->us);
	}

	*flip = 1;

	uint8_t newMaterialKey[2][5];
	memcpy(newMaterialKey[0],materialKey[1], 5*sizeof(uint8_t));
	memcpy(newMaterialKey[1], materialKey[0], 5*sizeof(uint8_t));
	return materialKeyIndex(newMaterialKey, sumOfRanks, 1 - b->us);

}

int FileKey(Board* b)
{
	uint8_t materialKey[2][5];
	for(int i=0; i<2; i++)
	{
		for(int j=4; j>=0;j--)
		{
			materialKey[i][j] = (char) popcnt(b->pieces[j+1][i]);
		}
	}

	return materialKeyIndex2(materialKey);
}


void printMaterialPattern(char* res, uint8_t materialKey[2][5], int8_t sumOfRanks, uint8_t sideToPlay)
{
	char* ptr = res;
	*(ptr++)=mapping[0];
	for(int i=4; i>= 0; i--)
		for(int j=0; j< materialKey[0][i]; j++)
			*(ptr++) = mapping[i+1];
	*(ptr++)='v';
	*(ptr++)=mapping[0];

	for(int i=4; i>= 0; i--)
			for(int j=0; j< materialKey[1][i]; j++)
				*(ptr++) = mapping[i+1];

	if(sumOfRanks >= 0)
	{
		*(ptr++) = '_';
		if(sumOfRanks >= 10)
		{
			*(ptr++) = (sumOfRanks / 10) + '0';
			*(ptr++) = (sumOfRanks % 10) + '0';
		}
		else
			*(ptr++) =  sumOfRanks + '0';
	}

	*(ptr++) = sideToPlay ? 'b' : 'w';
	*(ptr++)='\0';
}

void printMaterialPattern2(char* res, uint8_t materialKey[2][5])
{
	char* ptr = res;
	*(ptr++)=mapping[0];
	for(int i=4; i>= 0; i--)
		for(int j=0; j< materialKey[0][i]; j++)
			*(ptr++) = mapping[i+1];
	*(ptr++)='v';
	*(ptr++)=mapping[0];

	for(int i=4; i>= 0; i--)
			for(int j=0; j< materialKey[1][i]; j++)
				*(ptr++) = mapping[i+1];

	*(ptr++)='\0';

}

int materialKeyIndex(const uint8_t materialKey[2][5], int8_t sumOfRanks, uint8_t sideToPlay)
{
	int res=0;
	int n=0;
	res |= (sumOfRanks + 1);
	res |= sideToPlay << 5;
	for(int i=4; i>= 0; i--)
		for(int j=0; j< materialKey[0][i]; j++)
			res |= (i+1) << (6+3*(n++));
	res |= 6 << (6 + 3*(n++));

	for(int i=4; i>= 0; i--)
			for(int j=0; j< materialKey[1][i]; j++)
				res |= (i+1) << (6+3*(n++));

	return res;
}


int materialKeyIndex2(const uint8_t materialKey[2][5])
{
	int res=0;
	int n=0;
	for(int i=4; i>= 0; i--)
		for(int j=0; j< materialKey[0][i]; j++)
			res |= (i+1) << (3*(n++));
	res |= 6 << (3*(n++));

	for(int i=4; i>= 0; i--)
			for(int j=0; j< materialKey[1][i]; j++)
				res |= (i+1) << (3*(n++));

	return res;
}

void materialKeyIndexInverse(char* res, int index)
{
	char* ptr = res;

	int sumOfRanks = index & 31;
	index >>=5;

	int sideToPlay = index&1;
	index >>=1;

	(*ptr++) = 'K';
	while(index & 7)
	{
		if((index & 7) == 6)
		{
			(*ptr++) = 'v';
			(*ptr++) = 'K';
		}
		else
			(*ptr++) = mapping[(index & 7)];
		index >>= 3;
	}
	if(sumOfRanks)
	{
		sumOfRanks -= 1;
		*(ptr++) = '_';
		if(sumOfRanks >= 10)
		{
			*(ptr++) = ((char) (sumOfRanks / 10)) + '0';
			*(ptr++) = ((char) (sumOfRanks % 10)) + '0';
		}
		else
			*(ptr++) =  ((char) sumOfRanks) + '0';

	}
	*(ptr++) = sideToPlay ? 'b' : 'w';
	(*ptr)='\0';
}

void completeTBPattern(TBPattern* res)
{
	res->pawnful = res->materialKey[0][0] + res->materialKey[1][0];
	res->symmetric=1;
	res->cardinality=2;
	res->blackCardinality=1;
	res->leadPiece=0;
	for(int j=0;j<5;j++)
	{
		res->cardinality += res->materialKey[0][j] + res->materialKey[1][j];
		res->blackCardinality += res->materialKey[1][j];
		if(res->materialKey[0][j] != res->materialKey[1][j])
			res->symmetric=0;
	}
	uint8_t sidePriority[2] = {1 - res->sideToPlay, res->sideToPlay};
	const uint8_t priority[4] = {2, 3, 1, 4};
	for(int i=0; i<2; i++)
		for(int j=0;j<4;j++)
		{
			if(res->materialKey[sidePriority[i]][priority[j]] == 1)
				res->leadPiece=priority[j] + (i ? 0 : 4);
		}

	printMaterialPattern(res->pattern, res->materialKey, res->sumOfRanks, res->sideToPlay);
	res->nLegal=0;

	res->tbgenData = tbgenData[thisNode];
	res->movegenData = movegenData[thisNode];

	res->nIndex = fileSize(res);


	res->kingPatternIndex = tbgenData[thisNode]->kingPatterns[res->pawnful ? 1 : 0][min(5,res->leadPiece)][res->sideToPlay];
	res->inverseKingPatternIndex = tbgenData[thisNode]->kingPatternsInverse[res->pawnful ? 1 : 0][min(5,res->leadPiece)][res->sideToPlay];

	res->kingPatternBits = tbgenData[thisNode]->kingPatternsBits[res->pawnful ? 1 : 0][min(5,res->leadPiece)];
	res->kingPatternMask = (((uint32_t) 1) << res->kingPatternBits) - 1;
	res->kingPatternSize = tbgenData[thisNode]->kingPatternsSize[res->pawnful ? 1 : 0][min(5,res->leadPiece)][res->pawnful ? 4 : 0];

	if(res->pawnful)
	{
		res->pawnPatternIndex = tbgenData[thisNode]->pawnPatterns[res->pawnful-1][res->materialKey[1][0]][res->sumOfRanks];
		res->inversePawnPatternIndex = tbgenData[thisNode]->pawnPatternsInverse[res->pawnful-1][res->materialKey[1][0]][res->sumOfRanks];

		res->pawnPatternBits = tbgenData[thisNode]->pawnPatternsBits[res->pawnful - 1][res->materialKey[1][0]][res->sumOfRanks];
		res->pawnPatternMask = (((uint32_t) 1) << res->pawnPatternBits) - 1;
		res->pawnPatternSize = tbgenData[thisNode]->pawnPatternsSize[res->pawnful - 1][res->materialKey[1][0]][res->sumOfRanks];
	}

	res->touched=0;
	res->cumResets = 0;
	res->cumNonResets = 0;




}

void completeTBFile(TBFile* res)
{
	res->pawnful = res->materialKey[0][0] + res->materialKey[1][0];
	res->symmetric=1;
	res->cardinality=2;
	res->blackCardinality=1;
	res->leadPiece[0]=0;
	res->leadPiece[1]=0;
	for(int j=0;j<5;j++)
	{
		res->cardinality += res->materialKey[0][j] + res->materialKey[1][j];
		res->blackCardinality += res->materialKey[1][j];
		if(res->materialKey[0][j] != res->materialKey[1][j])
			res->symmetric=0;
	}
	for(int i=0; i<2; i++)
	{
		uint8_t sidePriority[2] = {1-i,i};
		const uint8_t priority[4] = {2, 3, 1, 4};
		for(int k=0; k<2; k++)
			for(int j=0;j<4;j++)
			{
				if(res->materialKey[sidePriority[k]][priority[j]] == 1)
					res->leadPiece[i]=priority[j] + (k ? 0 : 4);
			}
		res->kingPatternIndex[i] = tbgenData[thisNode]->kingPatterns[res->pawnful ? 1 : 0][min(5,res->leadPiece[i])][i];
		res->inverseKingPatternIndex[i] = tbgenData[thisNode]->kingPatternsInverse[res->pawnful ? 1 : 0][min(5,res->leadPiece[i])][i];
		if(res->pawnful)
			for(int j=0; j<4; j++)
				res->kingPatternSize[i][j] = tbgenData[thisNode]->kingPatternsSize[1][min(5,res->leadPiece[i])][j+1]-tbgenData[thisNode]->kingPatternsSize[1][min(5,res->leadPiece[i])][j];
		else
			res->kingPatternSize[i][0] = tbgenData[thisNode]->kingPatternsSize[0][min(5,res->leadPiece[i])][0];
	}

	printMaterialPattern2(res->pattern, res->materialKey);
	res->nLegal[0]=0;
	res->nLegal[1]=0;
	res->cumResets[0]=0;
	res->cumResets[1]=0;
	res->cumNonResets[0]=0;
	res->cumNonResets[1]=0;
	res->nFastIndex = 0;

	res->tbgenData = tbgenData[thisNode];
	res->movegenData = movegenData[thisNode];


	fillSlowIndexStructure(res);


}


int enumerateTBPatterns(TBPattern* patterns, int cardinality)
{
	uint8_t whiteMaterialPatterns[2000][5];
	uint8_t blackMaterialPatterns[2000][5];
	int nPieces = cardinality -2;

	int total=0;
	for(int i=0;i<=nPieces>>1;i++)
	{
		int totalBlack = sumsTo(i, 5, 5, 0, (uint8_t*) blackMaterialPatterns);
		int totalWhite = sumsTo(nPieces - i, 5, 5, 0, (uint8_t*) whiteMaterialPatterns);
		for(int j=0; j< totalBlack; j++)
		{
			for(int k=0; k < totalWhite; k++)
			{
				if((i< nPieces-i ) || strongerOrEqual(whiteMaterialPatterns[k], blackMaterialPatterns[j]))
				{
					memcpy(&(patterns[total].materialKey[0]), whiteMaterialPatterns[k], 5*sizeof(uint8_t));
					memcpy(&(patterns[total].materialKey[1]), blackMaterialPatterns[j], 5*sizeof(uint8_t));
					patterns[total].sumOfRanks = 0;
					completeTBPattern(patterns + total);
					total++;
				}
			}
		}
	}
	return total;
}

uint64_t fileSize(TBPattern* pattern)
{

	//Place kings and lead piece
	uint64_t res = (1 << tbgenData[thisNode]->kingPatternsBits[pattern->pawnful ? 1 : 0][min(5,pattern->leadPiece)]);

	//placePawns
	if(pattern->pawnful)
	{
		res <<= tbgenData[thisNode]->pawnPatternsBits[pattern->pawnful-1][pattern->materialKey[1][0]][pattern->sumOfRanks];
	}

	//place everything else

	for(int i=0; i<2; i++)
		for(int j=1; j<5; j++)
		{
			if(((i== pattern->sideToPlay) && (j != pattern->leadPiece)) || ((i != pattern->sideToPlay) && ((j+4) != pattern->leadPiece)))
			{
				switch(pattern->materialKey[i][j])
				{
				case 0:
					break;
				case 1:
					res <<= 6;
					break;
				case 2:
					res <<= 11;
					break;
				case 3:
					res <<= 16;
					break;
				case 4:
					res <<= 20;
					break;
				}
			}
		}

	return res;
}


uint64_t boardToIndexPawnless(Board* board, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)))
{
	int leadPiece = pattern->leadPiece;

	if(board->pieces[0][0] & FIRST_OCTANT)
		return boardToIndexGeneric(board, pattern, squareIdentity);
	if(board->pieces[0][0] & pattern->tbgenData->SECOND_OCTANT)
		return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
	if(board->pieces[0][0] & pattern->tbgenData->THIRD_OCTANT)
			return boardToIndexGeneric(board, pattern, squareRotate90);
	if(board->pieces[0][0] & pattern->tbgenData->FOURTH_OCTANT)
				return boardToIndexGeneric(board, pattern, squareFlipVertical);
	if(board->pieces[0][0] & pattern->tbgenData->FIFTH_OCTANT)
					return boardToIndexGeneric(board, pattern, squareRotate180);
	if(board->pieces[0][0] & pattern->tbgenData->SIXTH_OCTANT)
						return boardToIndexGeneric(board, pattern, squareFlipDiag);
	if(board->pieces[0][0] & pattern->tbgenData->SEVENTH_OCTANT)
							return boardToIndexGeneric(board, pattern, squareRotate270);

	if(board->pieces[0][0] & FIRST_RAY)
	{
		if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareIdentity);
		else if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
				else if(piece & pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareIdentity);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = applyBBSymmetry(board->pieces[j][i] & (pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);;
					uint64_t lowerLeftPieces = board->pieces[j][i] & (pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
						if(square > visAvis)
							return boardToIndexGeneric(board, pattern, squareIdentity);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, pattern, squareIdentity);
				}
			return boardToIndexGeneric(board, pattern, squareIdentity);
		}

	}

	if(board->pieces[0][0] & pattern->tbgenData->SECOND_RAY)
	{
		if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipVertical);
		else if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareRotate90);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & pattern->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareFlipVertical);
				else if(piece & pattern->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareRotate90);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t bb = applyBBSymmetry(board->pieces[j][i], squareFlipVertical);
					uint64_t upperRightPieces = applyBBSymmetry(bb & (pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = bb & (pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareRotate90);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, pattern, squareRotate90);
						if(square > visAvis)
							return boardToIndexGeneric(board, pattern, squareFlipVertical);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, pattern, squareFlipVertical);
				}
			return boardToIndexGeneric(board, pattern, squareFlipVertical);
		}
	}

	if(board->pieces[0][0] & pattern->tbgenData->THIRD_RAY)
	{
		if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipDiag);
		else if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareRotate180);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareFlipDiag);
				else if(piece & pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareRotate180);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t bb = applyBBSymmetry(board->pieces[j][i], squareFlipDiag);
					uint64_t upperRightPieces = applyBBSymmetry(bb & (pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = bb & (pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareRotate180);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, pattern, squareRotate180);
						if(square > visAvis)
							return boardToIndexGeneric(board, pattern, squareFlipDiag);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, pattern, squareFlipDiag);
				}
			return boardToIndexGeneric(board, pattern, squareFlipDiag);
		}
	}

	if(board->pieces[0][0] & pattern->tbgenData->FOURTH_RAY)
	{
		if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
		else if(board->pieces[0][1] & pattern->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareRotate270);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & pattern->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
				else if(piece & pattern->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, pattern, squareRotate270);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t bb = applyBBSymmetry(board->pieces[j][i], squareFlipHorizontal);
					uint64_t upperRightPieces = applyBBSymmetry(bb & (pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = bb & (pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareRotate270);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, pattern, squareRotate270);
						if(square > visAvis)
							return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
				}
			return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
		}
	}

	//Case left was eight octant

	return boardToIndexGeneric(board, pattern, squareFlipHorizontal);

}

uint64_t boardToSlowIndexPawnless(Board* board, TBFile* file, uint64_t (*boardToIndexGeneric) (Board*, TBFile*, int (*)(int)))
{
	int leadPiece = file->leadPiece[board->us];

	if(board->pieces[0][0] & FIRST_OCTANT)
		return boardToIndexGeneric(board, file, squareIdentity);
	if(board->pieces[0][0] & file->tbgenData->SECOND_OCTANT)
		return boardToIndexGeneric(board, file, squareFlipAntiDiag);
	if(board->pieces[0][0] & file->tbgenData->THIRD_OCTANT)
			return boardToIndexGeneric(board, file, squareRotate90);
	if(board->pieces[0][0] & file->tbgenData->FOURTH_OCTANT)
				return boardToIndexGeneric(board, file, squareFlipVertical);
	if(board->pieces[0][0] & file->tbgenData->FIFTH_OCTANT)
					return boardToIndexGeneric(board, file, squareRotate180);
	if(board->pieces[0][0] & file->tbgenData->SIXTH_OCTANT)
						return boardToIndexGeneric(board, file, squareFlipDiag);
	if(board->pieces[0][0] & file->tbgenData->SEVENTH_OCTANT)
							return boardToIndexGeneric(board, file, squareRotate270);

	if(board->pieces[0][0] & FIRST_RAY)
	{
		if(board->pieces[0][1] & file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareIdentity);
		else if(board->pieces[0][1] & file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareFlipAntiDiag);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareFlipAntiDiag);
				else if(piece & file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareIdentity);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = applyBBSymmetry(board->pieces[j][i] & (file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = board->pieces[j][i] & (file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, file, squareFlipAntiDiag);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, file, squareFlipAntiDiag);
						if(square > visAvis)
							return boardToIndexGeneric(board, file, squareIdentity);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, file, squareIdentity);
				}
			return boardToIndexGeneric(board, file, squareIdentity);
		}

	}

	if(board->pieces[0][0] & file->tbgenData->SECOND_RAY)
	{
		if(board->pieces[0][1] & file->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareFlipVertical);
		else if(board->pieces[0][1] & file->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareRotate90);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & file->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareFlipVertical);
				else if(piece & file->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareRotate90);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t bb = applyBBSymmetry(board->pieces[j][i], squareFlipVertical);
					uint64_t upperRightPieces = applyBBSymmetry(bb & (file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = bb & (file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, file, squareRotate90);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, file, squareRotate90);
						if(square > visAvis)
							return boardToIndexGeneric(board, file, squareFlipVertical);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, file, squareFlipVertical);
				}
			return boardToIndexGeneric(board, file, squareFlipVertical);
		}
	}

	if(board->pieces[0][0] & file->tbgenData->THIRD_RAY)
	{
		if(board->pieces[0][1] & file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareFlipDiag);
		else if(board->pieces[0][1] & file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareRotate180);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareFlipDiag);
				else if(piece & file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareRotate180);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t bb = applyBBSymmetry(board->pieces[j][i], squareFlipDiag);
					uint64_t upperRightPieces = applyBBSymmetry(bb & (file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = bb & (file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, file, squareRotate180);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, file, squareRotate180);
						if(square > visAvis)
							return boardToIndexGeneric(board, file, squareFlipDiag);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, file, squareFlipDiag);
				}
			return boardToIndexGeneric(board, file, squareFlipDiag);
		}
	}

	if(board->pieces[0][0] & file->tbgenData->FOURTH_RAY)
	{
		if(board->pieces[0][1] & file->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareFlipHorizontal);
		else if(board->pieces[0][1] & file->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, file, squareRotate270);
		else
		{
			if(leadPiece)
			{
				uint64_t piece = leadPiece < 5 ? board->pieces[leadPiece+1][board->us] : board->pieces[leadPiece-3][1-board->us];
				if(piece & file->tbgenData->SHALLOW_UPLEFT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareFlipHorizontal);
				else if(piece & file->tbgenData->SHALLOW_DOWNRIGHT_TRIANGLE)
					return boardToIndexGeneric(board, file, squareRotate270);
			}
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t bb = applyBBSymmetry(board->pieces[j][i], squareFlipHorizontal);
					uint64_t upperRightPieces = applyBBSymmetry(bb & (file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE), squareFlipAntiDiag);
					uint64_t lowerLeftPieces = bb & (file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, file, squareRotate270);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return boardToIndexGeneric(board, file, squareRotate270);
						if(square > visAvis)
							return boardToIndexGeneric(board, file, squareFlipHorizontal);
					}
					if(upperRightPieces)
						return boardToIndexGeneric(board, file, squareFlipHorizontal);
				}
			return boardToIndexGeneric(board, file, squareFlipHorizontal);
		}
	}

	//Case left was eight octant

	return boardToIndexGeneric(board, file, squareFlipHorizontal);

}


uint64_t boardToIndexPawnful(Board* board, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)))
{
	if(board->pieces[0][0] & RIGHT_HALF)
		return boardToIndexGeneric(board, pattern, squareIdentity);

	return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
}

uint64_t boardToSlowIndexPawnful(Board* board, TBFile* file, uint64_t (*boardToIndexGeneric) (Board*, TBFile*, int (*)(int)))
{
	if(board->pieces[0][0] & RIGHT_HALF)
		return boardToIndexGeneric(board, file, squareIdentity);

	return boardToIndexGeneric(board, file, squareFlipHorizontal);
}


int indexToBoard(uint64_t index, Board* board, TBPattern* pattern, int safe)
{
	//pawn pattern will go at the very top because pawn moves won't need to be searched


	board->us = pattern->sideToPlay;

	//Place the kings and lead piece
	uint64_t current = index & pattern->kingPatternMask;

	uint64_t leadPieceBB = 0;

	if(current >= pattern->kingPatternSize)
		return 0;

	index >>= pattern->kingPatternBits;

	current = pattern->kingPatternIndex[current];


	uint64_t whiteKingRegion;
	uint8_t whiteKingBits;
	uint32_t whiteKingMask;

	if(pattern->pawnful)
	{
		whiteKingRegion = RIGHT_HALF;
		whiteKingBits = 5;
		whiteKingMask = 31;
	}
	else
	{
		whiteKingRegion = FIRST_RAY | FIRST_OCTANT;
		whiteKingBits = 4;
		whiteKingMask = 15;
	}


	int whiteKingSquare = current & whiteKingMask;
	board->pieces[0][0] = pdep(squareToSquareBB(whiteKingSquare), whiteKingRegion);
	current >>= whiteKingBits;

	board->pieces[0][1] = squareToSquareBB(current&63);

	if(pattern->leadPiece)
	{
		current >>= 6;
		leadPieceBB = squareToSquareBB(current);
		if(pattern->leadPiece < 5)
			board->pieces[pattern->leadPiece+1][pattern->sideToPlay] = leadPieceBB;
		else
			board->pieces[pattern->leadPiece-3][1-pattern->sideToPlay] = leadPieceBB;
	}

	//Place the other non-pawn pieces
	uint64_t occupation;

	for(int i=0; i<2; i++)
		for(int j=1; j< 5; j++)
		{
			if(((i== pattern->sideToPlay) && (j != pattern->leadPiece)) || ((i != pattern->sideToPlay) && ((j+4) != pattern->leadPiece)))
			{
				switch(pattern->materialKey[i][j])
				{
				case 0:
					board->pieces[j+1][i] = 0;
					break;
				case 1:
					uint64_t square = index & 63;
					index >>= 6;
					board->pieces[j+1][i] = squareToSquareBB(square);
					break;
				case 2:
					current = index & 2047;
					if(current > 2015)
						return 0;
					index >>= 11;
					occupation = pattern->tbgenData->combinatorialMappings2[current];
					board->pieces[j+1][i] = squareToSquareBB(occupation & 63);
					occupation >>=6;
					board->pieces[j+1][i] |= squareToSquareBB(occupation);
					break;
				case 3:
					current = index & 65535;
					if(current > 41663)
						return 0;
					index >>= 16;
					occupation = pattern->tbgenData->combinatorialMappings3[current];
					board->pieces[j+1][i] = squareToSquareBB(occupation&63);
					occupation >>= 6;
					board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
					occupation >>= 6;
					board->pieces[j+1][i] |= squareToSquareBB(occupation);
					break;
				case 4:
					current = index & 1048575;
					if(current > 635375)
						return 0;
					index >>= 20;
					occupation = pattern->tbgenData->combinatorialMappings4[current];
					board->pieces[j+1][i] = squareToSquareBB(occupation&63);
					occupation >>= 6;
					board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
					occupation >>= 6;
					board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
					occupation >>= 6;
					board->pieces[j+1][i] |= squareToSquareBB(occupation);
				}
			}
		}

	//Place the pawns

	board->pieces[1][0] = 0;
	board->pieces[1][1] = 0;

	if(pattern->pawnful)
	{
		if(index >= pattern->pawnPatternSize)
			return 0;

		occupation = pattern->pawnPatternIndex[index];
		int i=0;
		while(i < pattern->materialKey[0][0])
		{
			board->pieces[1][0] |= squareToSquareBB(occupation&63);
			i++;
			occupation >>= 6;
		}
		while(occupation)
		{
			board->pieces[1][1] |= squareToSquareBB(occupation&63);
			occupation >>= 6;
		}
	}

	board->epSquare = 0;
	board->castlingRooks = 0;

	for(int i=0; i<2;i++)
	{
		board->allPieces[i] = 0;
		for(int j=0; j<6; j++)
			board->allPieces[i] |= board->pieces[j][i];
	}



	if(!safe) //Case where we did not necessarily start from a good index
	{

		//Check for collisions
		if(popcnt(board->allPieces[0] | board->allPieces[1]) != pattern->cardinality)
			return 0;

		if(!checkLegal(board, pattern->movegenData))
			return 0;

		board->checkers = checkers(board, board->us, pattern->movegenData);

		/*
		if(!checkExtra(board))
			return 0;
		*/

		//Only allow one version of symmetry along the antidiagnoal if both kings and the lead piece are on it.
		//In a specific piece order, the highest one on the upper right must come before the lower one on the lower right.



		if((!pattern->pawnful) && ((!pattern->leadPiece) || (leadPieceBB & ANTIDIAGONAL))  && (board->pieces[0][0] & FIRST_RAY) && (board->pieces[0][1] & ANTIDIAGONAL))
		{
			for(int i=0; i<2; i++)
					for(int j=2;j<6;j++)
					{
						uint64_t upperRightPieces = applyBBSymmetry(board->pieces[j][i] & (pattern->tbgenData->SHALLOW_UPRIGHT_TRIANGLE),squareFlipAntiDiag);
						uint64_t lowerLeftPieces = board->pieces[j][i] & (pattern->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
						while(lowerLeftPieces)
						{
							if(!upperRightPieces)
								return 0;
							int square = pop_lsb(&lowerLeftPieces);
							int visAvis = pop_lsb(&upperRightPieces);
							if(square < visAvis)
								return 0;
							if(square > visAvis)
								goto good;
						}
						if(upperRightPieces)
							goto good;
					}
		}



	}
	else
	{
		board->checkers = checkers(board, board->us, pattern->movegenData);
	}

good:

return 1;

}

int slowIndexToBoard(uint64_t index, Board* board, TBFile* file)
{

	board->us = (index < file->size[0]) ? 0 : 1;
	index = (board->us ? index - file->size[0] : index);

	uint32_t nPiecesInPawnRegion = 0;

	uint64_t prequel=0;

	if(file->pawnful)
	{
		for(int j=0; j < 3; j++)
		{
			if(index > file->nSlowIndex[board->us][j]-1)
			{
				nPiecesInPawnRegion +=1;
				index -= file->nSlowIndex[board->us][j];
			}
			else
				break;
		}
		prequel = file->tbgenData->kingPatternsSize[1][min(file->leadPiece[board->us],5)][nPiecesInPawnRegion];
	}


	uint32_t nPiecesPlaced=2;

	uint64_t placedSoFar=0;

	uint64_t leadPieceBB = 0;

	//Place the king and lead piece

	uint64_t current = file->kingPatternIndex[board->us][prequel + (index % file->kingPatternSize[board->us][nPiecesInPawnRegion])];

	index /= file->kingPatternSize[board->us][nPiecesInPawnRegion];



	uint64_t whiteKingRegion;
	uint32_t whiteKingMask;
	uint8_t whiteKingBits;

	if(file->pawnful)
	{
		whiteKingRegion = RIGHT_HALF;
		whiteKingMask = 31;
		whiteKingBits = 5;
	}
	else
	{
		whiteKingRegion = FIRST_OCTANT | FIRST_RAY;
		whiteKingMask = 15;
		whiteKingBits = 4;
	}

	int whiteKingSquare = current & whiteKingMask;
	board->pieces[0][0] = pdep(squareToSquareBB(whiteKingSquare), whiteKingRegion);
	current >>= whiteKingBits;

	board->pieces[0][1] = squareToSquareBB(current&63);

	placedSoFar = board->pieces[0][0] | board->pieces[0][1];

	if(file->leadPiece[board->us])
	{
		current >>= 6;
		leadPieceBB = squareToSquareBB(current);
		placedSoFar |= leadPieceBB;
		if(file->leadPiece[board->us] < 5)
		{
			board->pieces[file->leadPiece[board->us]+1][board->us] = leadPieceBB;
		}
		else
		{
			board->pieces[file->leadPiece[board->us]-3][1 - board->us] = leadPieceBB;
		}
		nPiecesPlaced = 3;
	}

	//Place pawns

	for(int i=0; i<2; i++)
	{
		if(!file->materialKey[i][0])
		{
			board->pieces[1][i]=0;
		}
		else
		{
			board->pieces[1][i]=0;
			int toPlace = file->materialKey[i][0];
			int basis = 48 - nPiecesInPawnRegion;
			uint32_t nChoices = file->tbgenData->combinatorialCoefficients[toPlace][basis];
			uint32_t squares = file->tbgenData->genericCombinatorials[toPlace][basis][index % nChoices];
			for(int k=0; k < toPlace; k++)
			{
				int thisPiece = (k == (toPlace - 1)) ? squares : (squares % basis);
				board->pieces[1][i] |= pdep(squareToSquareBB(thisPiece), file->tbgenData->PAWN_REGION & ~placedSoFar);
				if(k < toPlace - 1)
					squares /= basis;
			}
			placedSoFar |= board->pieces[1][i];
			nPiecesPlaced += toPlace;
			nPiecesInPawnRegion += toPlace;
			if(nPiecesPlaced < file->cardinality)
			index /= nChoices;
		}
	}

	//Place the other non-pawn pieces



	for(int i=0; i<2; i++)
		for(int j=1; j< 5; j++)
		{
			if(((i == board->us) && (j != file->leadPiece[board->us])) || ((i != board->us) && ((j+4) != file->leadPiece[board->us])))
			{
				if(!file->materialKey[i][j])
				{
					board->pieces[j+1][i]=0;
				}
				else
				{
					board->pieces[j+1][i]=0;
					int toPlace = file->materialKey[i][j];
					int basis = 64 - nPiecesPlaced;
					uint32_t nChoices = file->tbgenData->combinatorialCoefficients[toPlace][basis];
					uint32_t squares = file->tbgenData->genericCombinatorials[toPlace][basis][index % nChoices];
					for(int k=0; k < toPlace; k++)
					{
						int thisPiece = (k == (toPlace - 1)) ? squares : (squares % basis);
						board->pieces[j+1][i] |= pdep(squareToSquareBB(thisPiece), ~placedSoFar);
						if(k < toPlace - 1)
							squares /= basis;
					}
					placedSoFar |= board->pieces[j+1][i];
					nPiecesPlaced += toPlace;
					if(nPiecesPlaced < file->cardinality)
						index /= nChoices;
				}
			}
		}





	board->epSquare = 0;
	board->castlingRooks = 0;

	for(int i=0; i<2;i++)
	{
		board->allPieces[i] = 0;
		for(int j=0; j<6; j++)
			board->allPieces[i] |= board->pieces[j][i];
	}

	if(!checkLegal(board, file->movegenData))
		return 0;

	board->checkers = checkers(board, board->us, file->movegenData);

	/*
	if(!checkExtra(board))
		return 0;
	*/

	//Only allow one version of symmetry along the antidiagnoal if both kings and the lead piece are on it.
			//In a specific piece order, the highest one on the upper right must come before the lower one on the lower right.



	if((!file->pawnful) && ((!file->leadPiece[board->us]) || (leadPieceBB & ANTIDIAGONAL)) && (board->pieces[0][0] & FIRST_RAY) && (board->pieces[0][1] & ANTIDIAGONAL))
	{
		for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = applyBBSymmetry(board->pieces[j][i] & (file->tbgenData->SHALLOW_UPRIGHT_TRIANGLE),squareFlipAntiDiag);
					uint64_t lowerLeftPieces = board->pieces[j][i] & (file->tbgenData->SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return 0;
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = pop_lsb(&upperRightPieces);
						if(square < visAvis)
							return 0;
						if(square > visAvis)
							goto good;
					}
					if(upperRightPieces)
						goto good;
				}
	}


good:

	return 1;
}

uint64_t boardToIndex(Board* board, TBPattern* pattern, int (*symmetry)(int))
{
	uint64_t whiteKingRegion = pattern->pawnful ? RIGHT_HALF : (FIRST_OCTANT | FIRST_RAY);
	uint8_t whiteKingBits = nBits(popcnt(whiteKingRegion)-1);

	uint32_t kingPattern = squareBBToSquare(pext(applyBBSymmetry(board->pieces[0][0], symmetry), whiteKingRegion)) + (squareBBToSquare(applyBBSymmetry(board->pieces[0][1],symmetry)) << whiteKingBits);

	if(pattern->leadPiece)
	{
		uint64_t leadPieceBB = (pattern->leadPiece < 5) ? applyBBSymmetry(board->pieces[pattern->leadPiece+1][board->us],symmetry) : applyBBSymmetry(board->pieces[pattern->leadPiece - 3][1-board->us],symmetry);
		kingPattern |= squareBBToSquare(leadPieceBB) << (whiteKingBits + 6);
	}

	uint64_t index = pattern->inverseKingPatternIndex[kingPattern];
	uint8_t current = pattern->kingPatternBits;

	//Other non-pawn pieces

	for(int i=0; i<2; i++)
		for(int j=1; j < 5; j++)
			if(((i== pattern->sideToPlay) && (j != pattern->leadPiece)) || ((i != pattern->sideToPlay) && ((j+4) != pattern->leadPiece)))
			{
				uint32_t occupation=0;
				uint64_t bb;
				uint8_t location=0;
				switch(popcnt(board->pieces[j+1][i]))
				{
				case 0:
					break;
				case 1:
					index |= ((uint64_t) symmetry(squareBBToSquare(board->pieces[j+1][i]))) << current;
					current += 6;
					break;
				case 2:
					bb = applyBBSymmetry(board->pieces[j+1][i],symmetry);
					while(bb)
					{
						occupation |= pop_lsb(&bb) << location;
						location += 6;
					}
					index |= ((uint64_t) pattern->tbgenData->inverseCombinatorialMappings2[occupation]) << current;
					current += 11;
					break;
				case 3:
					bb = applyBBSymmetry(board->pieces[j+1][i],symmetry);
					while(bb)
					{
						occupation |= pop_lsb(&bb) << location;
						location += 6;
					}
					index |= ((uint64_t) pattern->tbgenData->inverseCombinatorialMappings3[occupation]) << current;
					current += 16;
					break;
				case 4:
					bb = applyBBSymmetry(board->pieces[j+1][i],symmetry);
					while(bb)
					{
						occupation |= pop_lsb(&bb) << location;
						location += 6;
					}
					index |= ((uint64_t) pattern->tbgenData->inverseCombinatorialMappings4[occupation]) << current;
					current += 20;
				}
			}

	// Pawns

	if(pattern->pawnful)
	{
		uint32_t pawnOccupation = 0;
		uint8_t location = 0;
		uint64_t bb = applyBBSymmetry(board->pieces[1][0], symmetry);
		while(bb)
		{
			pawnOccupation |= pop_lsb(&bb) << location;
			location += 6;
		}
		bb = applyBBSymmetry(board->pieces[1][1], symmetry);
		while(bb)
		{
			pawnOccupation |= pop_lsb(&bb) << location;
			location += 6;
		}

		index |= ((uint64_t) pattern->inversePawnPatternIndex[pawnOccupation]) << current;
	}

	return index;

}

uint64_t boardToSlowIndex(Board* board, TBFile* file, int (*symmetry)(int))
{
	uint64_t preIndex = board->us ? file->size[0] : 0;


	uint64_t whiteKingRegion = file->pawnful ? RIGHT_HALF : (FIRST_OCTANT | FIRST_RAY);
	uint8_t whiteKingBits = nBits(popcnt(whiteKingRegion)-1);

	uint32_t kingPattern = squareBBToSquare(pext(applyBBSymmetry(board->pieces[0][0], symmetry), whiteKingRegion)) + (squareBBToSquare(applyBBSymmetry(board->pieces[0][1],symmetry)) << whiteKingBits);

	uint64_t placedSoFar = applyBBSymmetry(board->pieces[0][0],symmetry) | applyBBSymmetry(board->pieces[0][1],symmetry);

	uint32_t nPiecesInPawnRegion = popcnt(placedSoFar & file->tbgenData->PAWN_REGION);

	int nPiecesPlaced = 2;

	int leadPiece = file->leadPiece[board->us];

	if(file->leadPiece[board->us])
	{
		uint64_t leadPieceBB = (leadPiece < 5) ? applyBBSymmetry(board->pieces[leadPiece+1][board->us],symmetry) : applyBBSymmetry(board->pieces[leadPiece - 3][1-board->us],symmetry);
		kingPattern |= squareBBToSquare(leadPieceBB) << (whiteKingBits + 6);
		nPiecesInPawnRegion += popcnt(leadPieceBB & file->tbgenData->PAWN_REGION);
		nPiecesPlaced = 3;
		placedSoFar |= leadPieceBB;
	}

	uint64_t index;
	uint32_t current;

	if(file->pawnful)
	{
		index = (uint64_t) file->inverseKingPatternIndex[board->us][kingPattern] - file->tbgenData->kingPatternsSize[1][min(file->leadPiece[board->us],5)][nPiecesInPawnRegion];
		current = file->kingPatternSize[board->us][nPiecesInPawnRegion];
		for(uint32_t j=0; j < nPiecesInPawnRegion; j++)
				preIndex += file->nSlowIndex[board->us][j];
	}
	else
	{
		index = (uint64_t) file->inverseKingPatternIndex[board->us][kingPattern];
		current = file->kingPatternSize[board->us][0];
	}




	//Pawns

	for(int i=0; i<2; i++)
		if(board->pieces[1][i])
		{
			int toPlace = popcnt(board->pieces[1][i]);
			int basis = 48 - nPiecesInPawnRegion;
			uint32_t nChoices = file->tbgenData->combinatorialCoefficients[toPlace][basis];
			uint64_t bb = applyBBSymmetry(board->pieces[1][i], symmetry);
			uint64_t bb2 = bb;
			uint64_t myIndex = 0;
			uint32_t myCurrent = 1;
			for(int k=0; k < toPlace; k++)
			{
				myIndex += ((uint64_t)squareBBToSquare(pext(bb2, file->tbgenData->PAWN_REGION & ~ placedSoFar))) * myCurrent;
				if(k < toPlace - 1)
				{
					myCurrent *= basis;
					pop_lsb(&bb2);
				}
			}
			placedSoFar |= bb;
			nPiecesPlaced += toPlace;
			nPiecesInPawnRegion += toPlace;
			index += ((uint64_t) file->tbgenData->genericCombinatorialsInverse[toPlace][basis][myIndex]) * current;
			current *= nChoices;
		}


	//Other non-pawn pieces

	for(int i=0; i<2; i++)
		for(int j=1; j < 5; j++)
		{
			if(((i == board->us) && (j != file->leadPiece[board->us])) || ((i != board->us) && ((j+4) != file->leadPiece[board->us])))
			{
				if(board->pieces[j+1][i])
				{
					int toPlace = popcnt(board->pieces[j+1][i]);
					int basis = 64 - nPiecesPlaced;
					uint32_t nChoices = file->tbgenData->combinatorialCoefficients[toPlace][basis];
					uint64_t bb = applyBBSymmetry(board->pieces[j+1][i],symmetry);
					uint64_t bb2=bb;
					uint64_t myIndex = 0;
					uint32_t myCurrent = 1;
					for(int k=0; k < toPlace; k++)
					{
						myIndex += ((uint64_t) squareBBToSquare(pext(bb2, ~ placedSoFar))) * myCurrent;
						if(k < toPlace - 1)
						{
							myCurrent *= basis;
							pop_lsb(&bb2);
						}
					}
					placedSoFar |= bb;
					nPiecesPlaced += toPlace;
					index += ((uint64_t) file->tbgenData->genericCombinatorialsInverse[toPlace][basis][myIndex]) * current;
					if(nPiecesPlaced < file->cardinality)
						current *= nChoices;
				}
			}
		}


	return preIndex + index;


}


void* threadCountLegalPositions(void* arg)
{
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) arg;
	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	Position pos;
	int goodSoFar = 1;

	for(uint64_t i=data->startIndex; goodSoFar && (i<data->startIndex+data->nPositions); i++)
	{
		if(indexToBoard(i, &(pos.board), data->pattern, 0))
		{
			data->nLegal+=1;
			data->goodIndex[i] = 1;



			//From here integrity testing starts; comment out if just want to count legal

			Board b2;


			copyBoard(&(pos.board), &b2);
			data->seed = rand64(data->seed);
			int s = data->pattern->pawnful ? (data->seed % 2) : (data->seed % 8);
			uint64_t (*symmetry)(uint64_t) = (data->pattern->pawnful ? symmetryPawnful(s) : symmetryPawnless(s));
			applySymmetry2(&b2, symmetry);

			//Test of inverse index mapping

			uint64_t newIndex = data->pattern->pawnful ? boardToIndexPawnful(&b2, data->pattern, boardToIndex) : boardToIndexPawnless(&b2, data->pattern, boardToIndex);
			if(newIndex != i)
			{
				printf("Problem in inverse index mapping !\n");
				char response[100];
				Position p2;
				posToFen(&pos, 1, response);
				printf("Index before: %" PRIu64 " Fen before : %s\n", i, response);
				copyBoard(&b2,&(p2.board));
				posToFen(&p2, 1, response);
				printf("Index after: %" PRIu64 " Fen after : %s\n", newIndex, response);
				goodSoFar = 0;
			}

			//Test of inverse slow index mapping

			uint64_t slowIndex = data->pattern->pawnful ? boardToSlowIndexPawnful(&b2, TBFiles[data->pattern->fileKey], boardToSlowIndex) :  boardToSlowIndexPawnless(&b2, TBFiles[data->pattern->fileKey], boardToSlowIndex);
			slowIndexToBoard(slowIndex, &b2, TBFiles[data->pattern->fileKey]);
			if((!isEqual(&b2, &(pos.board))) || (slowIndex > ((data->pattern->sideToPlay ? TBFiles[data->pattern->fileKey]->size[0] : 0) +TBFiles[data->pattern->fileKey]->size[data->pattern->sideToPlay])))
			{
				printf("Problem in inverse slow index mapping !\n");
				goodSoFar = 0;
			}
		}

	}


	return NULL;
}

void* threadCheckStability(void* arg)
{

	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) arg;

	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	Position pos;
	Move moves[256];
	int goodSoFar = 1;

	for(uint64_t i=data->startIndex; goodSoFar && (i<data->startIndex+data->nPositions); i++)
	{
		if(data->goodIndex[i])
		{
			indexToBoard(i, &(pos.board), data->pattern, 1);

			Board b;

			copyBoard(&(pos.board),&b);

			int nonResets = -1;
			int resets = -1;

			//Test of stability by movegen


			//Non-resets


			data->seed = rand64(data->seed);
			int s = data->pattern->pawnful ? (data->seed % 2) : (data->seed % 8);


			uint64_t (*symmetry)(uint64_t) = (data->pattern->pawnful ? symmetryPawnful(s) : symmetryPawnless(s));
			int flip=0;

			Board b2;

			copyBoard(&b,&(pos.board));

			applySymmetry2(&(pos.board), symmetry);


			int nMoves = generate_non_resets(&(pos.board), moves, data->pattern->movegenData);

			data->cumNonResets += nMoves;
			uint8_t nLegal = (uint8_t) nMoves;

			if((nonResets > -1) && (nMoves != nonResets))
				printf("Problem after symmetry non reset");
			else
				nonResets = nMoves;

			for(int m = 0; goodSoFar & (m < nMoves); m++)
			{
				int key;

				if(makeMove(&(pos.board), &moves[m], data->pattern->movegenData))
				{
					int newTBKey = TBKey(&(pos.board), &flip);

					if(data->pattern->symmetric)
					{
						if(!flip)
							printf("Problem with flip @1\n");
						inverseColors(&(pos.board),&b2);
						key = materialKeyIndex(data->pattern->materialKey, data->pattern->sumOfRanks, data->pattern->sideToPlay);
					}
					else
					{
						if(flip)
							printf("Problem with flip @2");
						copyBoard(&(pos.board),&b2);
						key = materialKeyIndex(data->pattern->materialKey, data->pattern->sumOfRanks, 1 - data->pattern->sideToPlay);
					}

					undoMove(&(pos.board), &moves[m]);



					if((key != newTBKey) ||(key != TBKey(&b2,&flip)) || flip)
					{
							printf("Problem with TB Key: %s - %s - %d -%d - %d - %d \n", data->pattern->pattern, TBPatterns[key]->pattern, key, newTBKey, key&31, newTBKey&31);
							goodSoFar = 0;
					}




					uint64_t newIndex = data->pattern->pawnful ? boardToIndexPawnful(&b2, TBPatterns[key], boardToIndex) : boardToIndexPawnless(&b2, TBPatterns[key], boardToIndex);

					Board b3;

					if(newIndex > TBPatterns[key]->nIndex)
					{
						printf("Invalid index in non-resets movegen !|n");
						goodSoFar = 0;
					}

					if(goodSoFar && indexToBoard(newIndex, &b3,TBPatterns[key], 0))
					{

						int isKnownBoard = 0;
						int maxSymmetry = TBPatterns[key]->pawnful ? 2 : 8;
						for(int sym=0; sym< maxSymmetry; sym++)
						{
							Board b4;
							copyBoard(&b3, &b4);
							symmetry = TBPatterns[key]->pawnful ? symmetryPawnful(sym) : symmetryPawnless(sym);
							applySymmetry2(&b4, symmetry);
							if(isEqual(&b4, &b2))
							{
								isKnownBoard = 1;
								break;
							}
						}
						if(!isKnownBoard)
						{
							char response[1000];
							Position p;
							printf("Issue with unknown board after non-reset\n");
							memcpy(&(p.board), &b2, sizeof(Board));
							posToFen(&p, 1, response);
							printf("%s\n\n", response);
							memcpy(&(p.board), &b3, sizeof(Board));
							posToFen(&p, 1, response);
							printf("%s\n\n", response);
							goodSoFar=0;
						}

					}
					else
					{
						printf("Problem in non-resets movegen !\n");
						Position p;
						printf("%d\n", indexToBoard(newIndex, &b3, TBPatterns[key], 0));
						char response[1000];
						memcpy(&(p.board), &b2, sizeof(Board));
						posToFen(&p, 1, response);
						printf("%s\n\n", response);
						memcpy(&(p.board), &b3, sizeof(Board));
						posToFen(&p, 1, response);
						printf("%s\n\n", response);
						goodSoFar = 0;

					}

				}
			}



			//Resets

			nMoves = generate_resets(&(pos.board), moves, data->pattern->movegenData);

			data->cumResets += nMoves;
			nLegal += (uint8_t) nMoves;
			data->maxLegal = (uint8_t) max(data->maxLegal, nLegal);


			if((resets > -1) && (nMoves != resets))
				printf("Problem after symmetry resets");
			else
				resets = nMoves;

			for(int m=0; goodSoFar & (m < nMoves); m++)
			{
				int key;

				if(makeMove(&(pos.board), &moves[m], data->pattern->movegenData))
				{
					key = TBKey(&(pos.board), &flip);
					int there = find_index(key, data->dependencies, data->nDependencies);
					if(there < 0)
					{
						printf("Problem with unloaded dependency - %d\n", flip);
						//char response[1000];
						//graphicBoard(&(pos.board), response);
						//printf("%s\n", response);
						printf("%s - %s\n", data->pattern->pattern, TBPatterns[key]->pattern);
						goodSoFar=0;
					}
					else
					{
						data->hitDependencies[there] = 1;
					}

					if(flip)
					{
						inverseColors(&(pos.board),&b2);
					}
					else
					{
						copyBoard(&(pos.board),&b2);
					}


					b2.epSquare = 0;

					uint64_t newIndex = TBPatterns[key]->pawnful ? boardToIndexPawnful(&b2, TBPatterns[key]->copies[data->numaNode], boardToIndex) : boardToIndexPawnless(&b2, TBPatterns[key]->copies[data->numaNode], boardToIndex);

					Board b3;
					if(newIndex > TBPatterns[key]->nIndex)
					{
						printf("Invalid index in reset movegen !|n");
						goodSoFar = 0;
					}

					if(goodSoFar && indexToBoard(newIndex, &b3,TBPatterns[key]->copies[data->numaNode], 0))
					{

						int isKnownBoard = 0;
						int maxSymmetry = TBPatterns[key]->pawnful ? 2 : 8;
						for(int sym=0; sym< maxSymmetry; sym++)
						{
							Board b4;
							copyBoard(&b3, &b4);
							symmetry = TBPatterns[key]->pawnful ? symmetryPawnful(sym) : symmetryPawnless(sym);
							applySymmetry2(&b4, symmetry);
							if(isEqual(&b4, &b2))
							{
								isKnownBoard = 1;
								break;
							}
						}
						if(!isKnownBoard)
						{
							char response[1000];
							Position p;
							printf("Issue with unknown board after reset\n");
							memcpy(&(p.board), &b2, sizeof(Board));
							posToFen(&p, 1, response);
							printf("%s\n\n", response);
							memcpy(&(p.board), &b3, sizeof(Board));
							posToFen(&p, 1, response);
							printf("%s\n\n", response);
							goodSoFar=0;
						}

					}
					else
					{
						printf("Problem in reset movegen !\n");
						Position p;
						printf("%d\n", indexToBoard(newIndex, &b3, TBPatterns[key], 0));
						char response[1000];
						memcpy(&(p.board), &b2, sizeof(Board));
						posToFen(&p, 1, response);
						printf("%s\n\n", response);
						memcpy(&(p.board), &b3, sizeof(Board));
						posToFen(&p, 1, response);
						printf("%s\n\n", response);
						goodSoFar = 0;

					}

					if(pos.board.epSquare)
					{
						Move epMoves[2];
						int nep = generate_en_passant(&(pos.board), epMoves, data->pattern->movegenData);

						for(int mep=0; goodSoFar & (mep < nep); mep++)
						{
							if(makeMove(&(pos.board), &epMoves[mep], data->pattern->movegenData))
							{
								key = TBKey(&(pos.board), &flip);
								there = find_index(key, data->dependencies, data->nDependencies);
								if(there < 0)
								{
									printf("Problem with unloaded dependency after ep \n");
									printf("%s - %s\n", data->pattern->pattern, TBPatterns[key]->pattern);
									goodSoFar=0;
								}
								else
								{
									data->hitDependencies[there] = 1;
								}


								if(flip)
								{
									inverseColors(&(pos.board),&b2);
								}
								else
								{
									copyBoard(&(pos.board),&b2);
								}

								newIndex = TBPatterns[key]->pawnful ? boardToIndexPawnful(&b2, TBPatterns[key]->copies[data->numaNode], boardToIndex) : boardToIndexPawnless(&b2, TBPatterns[key]->copies[data->numaNode], boardToIndex);

								if(newIndex > TBPatterns[key]->nIndex)
								{
									printf("Invalid index in ep movegen !|n");
									goodSoFar = 0;
								}

								if(goodSoFar && indexToBoard(newIndex, &b3,TBPatterns[key]->copies[data->numaNode], 0))
								{

									int isKnownBoard = 0;
									int maxSymmetry = TBPatterns[key]->pawnful ? 2 : 8;
									for(int sym=0; sym< maxSymmetry; sym++)
									{
										Board b4;
										copyBoard(&b3, &b4);
										symmetry = TBPatterns[key]->pawnful ? symmetryPawnful(sym) : symmetryPawnless(sym);
										applySymmetry2(&b4, symmetry);
										if(isEqual(&b4, &b2))
										{
											isKnownBoard = 1;
											break;
										}
									}
									if(!isKnownBoard)
									{
										char response[1000];
										Position p;
										printf("Issue with unknown board after ep\n");
										memcpy(&(p.board), &b2, sizeof(Board));
										posToFen(&p, 1, response);
										printf("%s\n\n", response);
										memcpy(&(p.board), &b3, sizeof(Board));
										posToFen(&p, 1, response);
										printf("%s\n\n", response);
										goodSoFar=0;
									}

								}
								else
								{
									printf("Problem in ep movegen !\n");
									Position p;
									printf("%d\n", indexToBoard(newIndex, &b3, TBPatterns[key], 0));
									char response[1000];
									memcpy(&(p.board), &b2, sizeof(Board));
									posToFen(&p, 1, response);
									printf("%s\n\n", response);
									memcpy(&(p.board), &b3, sizeof(Board));
									posToFen(&p, 1, response);
									printf("%s\n\n", response);
									goodSoFar = 0;

													}

								undoMove(&(pos.board), &epMoves[mep]);
							}
						}
					}

					undoMove(&(pos.board),&moves[m]);
				}

			}
		}





	}

	return NULL;
}

void* threadCountLegalPositions2(void* arg)
{
	struct threadCountLegalPositions2Arguments* data = (struct threadCountLegalPositions2Arguments*) arg;
	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(data->core, &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	Board board;
	for(uint64_t i=data->startIndex; i<data->startIndex+data->nPositions; i++)
	{
		if(slowIndexToBoard(i, &board, data->file))
		{
			data->nLegal[board.us]+=1;
		}
	}

	return NULL;
}



void countLegalPositions(TBPattern* pattern)
{
	pattern->nLegal=0;

	int* dependencyKeys = (int*) malloc(100 * sizeof(int));
	int* hitDependencies = (int*) malloc(100 * sizeof(int));
	memset(hitDependencies, 0, 100* sizeof(int));

	uint8_t* goodIndex = (uint8_t*) large_page_alloc(pattern->nIndex * sizeof(uint8_t));

	memset(goodIndex, 0, pattern->nIndex * sizeof(uint8_t));

	int nDependencies = dependencies(pattern, dependencyKeys);



	for(int i = 0; i < nDependencies; i++)
	{
		if(!TBPatterns[dependencyKeys[i]]->touched)
		{
			printf("Problem with untouched dependency ; %s - %s\n", pattern->pattern, TBPatterns[dependencyKeys[i]]->pattern);
		}
	}



	uint64_t initialSeed = 1208638851163104656uLL;

	uint64_t indexPerThread = pattern->nIndex/nThreads;
	uint64_t residual = pattern->nIndex % nThreads;
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) malloc(nThreads * sizeof(struct threadCountLegalPositionsArguments));
	for(uint64_t i=0; i< residual; i++)
	{
		(data+i)->startIndex = ((uint64_t) i) * (indexPerThread+1);
		(data+i)->nPositions = indexPerThread + 1;
		(data+i)->pattern = pattern->copies[numaNodes[i]];
		(data+i)->nLegal=0;
		(data+i)->seed = initialSeed + i;
		(data+i)->dependencies = dependencyKeys;
		(data+i)->hitDependencies = hitDependencies;
		(data+i)->nDependencies = nDependencies;
		(data+i)->goodIndex = goodIndex;
		(data+i)->cumResets = 0;
		(data+i)->cumNonResets = 0;
		(data+i)->maxLegal = 0;
		(data+i)->core = cores[i];
		(data+i)->numaNode = numaNodes[i];
	}
	for(uint64_t i=residual; i < (uint64_t) nThreads; i++)
	{
		(data+i)->startIndex = residual * (indexPerThread+1) + (((uint64_t) i)-residual) * indexPerThread;
		(data+i)->nPositions = indexPerThread;
		(data+i)->pattern = pattern->copies[numaNodes[i]];
		(data+i)->nLegal=0;
		(data+i)->seed = initialSeed + i;
		(data+i)->dependencies = dependencyKeys;
		(data+i)->hitDependencies = hitDependencies;
		(data+i)->nDependencies = nDependencies;
		(data+i)->goodIndex = goodIndex;
		(data+i)->cumResets = 0;
		(data+i)->cumNonResets = 0;
		(data+i)->maxLegal = 0;
		(data+i)->core = cores[i];
		(data+i)->numaNode = numaNodes[i];
	}

	for(int i=1;i<nThreads;i++)
	{
		pthread_create(threads+i, NULL, threadCountLegalPositions, (void*) (data+i));
	}

	threadCountLegalPositions(data);


	for(int i=1;i<nThreads;i++)
	{
		pthread_join(threads[i], NULL);
	}

	for(int i=0; i<nThreads;i++)
	{
		pattern->nLegal += (data+i)->nLegal;
	}


	for(int i=1;i<nThreads;i++)
	{
		pthread_create(threads+i, NULL, threadCheckStability, (void*) (data+i));
	}

	threadCheckStability(data);

	for(int i=1;i<nThreads;i++)
	{
		pthread_join(threads[i], NULL);
	}

	pattern->maxLegal=0;
	for(int i=0; i<nThreads;i++)
	{
		pattern->cumResets += (data+i)->cumResets;
		pattern->cumNonResets += (data+i)->cumNonResets;
		pattern->maxLegal = (uint8_t) max(pattern->maxLegal, (data+i)->maxLegal);
	}


	//printf("Looping through unhit dependencies : \n");


	for(int i = 0; i < nDependencies; i++)
	{
		if(!hitDependencies[i])
		{
			printf("Problem ! Unhit dependency : %s %s \n", pattern->pattern, TBPatterns[dependencyKeys[i]]->pattern);
		}
	}


	//printf("Work completed\n");


	pattern->touched = 1;


	free(data);
	free(dependencyKeys);
	free(hitDependencies);
	free(goodIndex);

}

void countLegalPositions2(TBFile* file)
{
	file->nLegal[0] = 0;
	file->nLegal[1] = 0;
	memset(file->maxLegal,0, 2*sizeof(uint8_t));
	memset(file->cumResets,0, 2*sizeof(uint64_t));
	memset(file->cumNonResets,0, 2*sizeof(uint64_t));

	for(int i=0; i< file->nPatterns; i++)
	{
		countLegalPositions(TBPatterns[file->patternKeys[i]]);
		file->nLegal[TBPatterns[file->patternKeys[i]]->sideToPlay] += TBPatterns[file->patternKeys[i]]->nLegal;
		file->cumResets[TBPatterns[file->patternKeys[i]]->sideToPlay] += TBPatterns[file->patternKeys[i]]->cumResets;
		file->cumNonResets[TBPatterns[file->patternKeys[i]]->sideToPlay] += TBPatterns[file->patternKeys[i]]->cumNonResets;
		file->maxLegal[TBPatterns[file->patternKeys[i]]->sideToPlay]  = (uint8_t) max(file->maxLegal[TBPatterns[file->patternKeys[i]]->sideToPlay], TBPatterns[file->patternKeys[i]]->maxLegal);
	}
}

void countLegalPositions3(TBFile* file)
{
	file->nLegal[0]=0;
	file->nLegal[1]=0;

	uint64_t indexPerThread = (file->size[0]+file->size[1])/nThreads;
	uint64_t residual = (file->size[0] + file->size[1]) % nThreads;
	struct threadCountLegalPositions2Arguments* data = (struct threadCountLegalPositions2Arguments*) malloc(nThreads * sizeof(struct threadCountLegalPositions2Arguments));
	for(uint64_t i=0; i< residual; i++)
	{
		(data+i)->startIndex = ((uint64_t) i) * (indexPerThread+1);
		(data+i)->nPositions = indexPerThread + 1;
		(data+i)->file = file;
		(data+i)->nLegal[0]=0;
		(data+i)->nLegal[1]=0;
		(data+i)->core = cores[i];
	}
	for(uint64_t i=residual; i < (uint64_t) nThreads; i++)
	{
		(data+i)->startIndex = residual * (indexPerThread+1) + (((uint64_t) i)-residual) * indexPerThread;
		(data+i)->nPositions = indexPerThread;
		(data+i)->file = file->copies[numaNodes[i]];
		(data+i)->nLegal[0]=0;
		(data+i)->nLegal[1]=0;
		(data+i)->core = cores[i];
	}

	for(int i=1;i<nThreads;i++)
	{
		pthread_create(threads+i, NULL, threadCountLegalPositions2, (void*) (data+i));
	}

	threadCountLegalPositions2(data);

	for(int i=1;i<nThreads;i++)
	{
		pthread_join(threads[i], NULL);
	}

	for(int i=0; i<nThreads;i++)
	{
		file->nLegal[0] += (data+i)->nLegal[0];
		file->nLegal[1] += (data+i)->nLegal[1];
	}

	free(data);




}

void fillSlowIndexStructure(TBFile* file)
{

	for(int i=0; i<2; i++)
		for(int j=0; j<4; j++)
			file->nSlowIndex[i][j]=0;

	if(file->pawnful)
	{
		for(int i=0; i< (file->symmetric ? 1 : 2); i++)
			for(int j=0; j< 4; j++)
			{

				//Place the kings and the lead piece


				file->nSlowIndex[i][j] = file->tbgenData->kingPatternsSize[1][min(5,file->leadPiece[i])][j+1] - file->tbgenData->kingPatternsSize[1][min(5,file->leadPiece[i])][j];
				int nPiecesPlaced = (file->leadPiece[i] ? 3 : 2);
				int nPiecesPlacedInPawnRegion = j;

				//Place pawns

				for(int k=0; k<2; k++)
				{
					file->nSlowIndex[i][j] *= file->tbgenData->combinatorialCoefficients[file->materialKey[k][0]][48 - nPiecesPlacedInPawnRegion];
					nPiecesPlaced += file->materialKey[k][0];
					nPiecesPlacedInPawnRegion += file->materialKey[k][0];
				}

				//Place everything else

				for(int k=0; k<2; k++)
					for(int l = 1; l < 5; l++)
						if(((i == k) && (l != file->leadPiece[i])) || ((i != k) && ( (l+4) != file->leadPiece[i])))
						{
							file->nSlowIndex[i][j] *= file->tbgenData->combinatorialCoefficients[file->materialKey[k][l]][64 - nPiecesPlaced];
							nPiecesPlaced += file->materialKey[k][l];
						}
			}

	}
	else
	{
		for(int i=0; i < (file->symmetric ? 1 : 2); i++)
		{
			//Place the kings and the lead piece

			file->nSlowIndex[i][0] = file->tbgenData->kingPatternsSize[0][min(5,file->leadPiece[i])][0];
			int nPiecesPlaced = (file->leadPiece[i] ? 3 : 2);


			//Place everything else

			for(int k=0; k<2; k++)
				for(int l = 1; l < 5; l++)
					if(((i == k) && (l != file->leadPiece[i])) || ((i != k) && ( (l+4) != file->leadPiece[i])))
					{
						file->nSlowIndex[i][0] *= file->tbgenData->combinatorialCoefficients[file->materialKey[k][l]][64 - nPiecesPlaced];
						nPiecesPlaced += file->materialKey[k][l];
					}

		}


	}

	for(int i=0; i<2; i++)
		file->size[i] = file->nSlowIndex[i][0] +  file->nSlowIndex[i][1] +  file->nSlowIndex[i][2] +  file->nSlowIndex[i][3];

}

void strToMaterialKey(char* str, uint8_t materialKey[2][5])
{
	char* ptr = str+1;
	int us=0;
	for(int i=0;i<2;i++)
		for(int j=0;j<5;j++)
			materialKey[i][j]=0;
	while(*ptr != '\0')
	{
		if(*(ptr) == 'v')
			us++;
		else if(*(ptr) != 'K')
			materialKey[us][inverseMapping[(int) *ptr]-1] += 1;
		ptr++;
	}
}

void fillKingPatterns()
{
	memset(&(tbgenData[thisNode]->kingPatternsSize[0][0][0]), 0, 60 * sizeof(uint32_t));
	uint32_t otherKingPatternsSize[2][6][5];
	memset(&(otherKingPatternsSize[0][0][0]), 0, 60 * sizeof(uint32_t));

	uint64_t whiteKingSquares = FIRST_OCTANT;
	uint64_t blackKingSquares = ~ ((uint64_t) 0);
	uint64_t leadPieceSquares = ~ ((uint64_t) 0);


	uint32_t* tempKingPatterns[2][6][2];
	uint32_t* tempKingPatternsInverse[2][6][2];

	for(int i=0;i<2;i++)
		for(int j=0; j<6; j++)
			for(int k=0; k<2; k++)
			{
				tempKingPatterns[i][j][k] = (uint32_t*) malloc(131072 * sizeof(uint32_t));
				tempKingPatternsInverse[i][j][k] = (uint32_t*) malloc(131072 * sizeof(uint32_t));
			}





	fillKingPatterns2(0, whiteKingSquares, blackKingSquares, leadPieceSquares, tempKingPatterns, tempKingPatternsInverse, otherKingPatternsSize);


	whiteKingSquares = FIRST_RAY;
	blackKingSquares = tbgenData[thisNode]->SHALLOW_UPRIGHT_TRIANGLE;
	leadPieceSquares = ~ ((uint64_t) 0);


	fillKingPatterns2(0, whiteKingSquares, blackKingSquares, leadPieceSquares, tempKingPatterns, tempKingPatternsInverse, otherKingPatternsSize);

	whiteKingSquares = FIRST_RAY;
	blackKingSquares = ANTIDIAGONAL;
	leadPieceSquares = tbgenData[thisNode]->UPRIGHTTRIANGLE;



	fillKingPatterns2(0, whiteKingSquares, blackKingSquares, leadPieceSquares, tempKingPatterns, tempKingPatternsInverse, otherKingPatternsSize);


	whiteKingSquares = RIGHT_HALF;
	blackKingSquares = ~ ((uint64_t) 0);
	leadPieceSquares = ~ ((uint64_t) 0);




	fillKingPatterns2(1, whiteKingSquares, blackKingSquares, leadPieceSquares, tempKingPatterns, tempKingPatternsInverse, otherKingPatternsSize);

	for(int i=0; i<2;i++)
		for(int j=0; j<6; j++)
			tbgenData[thisNode]->kingPatternsBits[i][j] = nBits((uint64_t ) tbgenData[thisNode]->kingPatternsSize[i][j][0]);




	//Pawnless patterns are just copied

	for(int j=0; j<6; j++)
		for(int k=0; k<2; k++)
		{
			tbgenData[thisNode]->kingPatterns[0][j][k] = (uint32_t*) numa_alloc_local(tbgenData[thisNode]->kingPatternsSize[0][j][0] * sizeof(uint32_t));
			tbgenData[thisNode]->kingPatternsInverse[0][j][k] = (uint32_t*) numa_alloc_local(16*64 *(j ? 64 : 1) * sizeof(uint32_t));
			memcpy(tbgenData[thisNode]->kingPatterns[0][j][k], tempKingPatterns[0][j][k], tbgenData[thisNode]->kingPatternsSize[0][j][0] * sizeof(uint32_t));
			memcpy(tbgenData[thisNode]->kingPatternsInverse[0][j][k], tempKingPatternsInverse[0][j][k], 16*64 *(j ? 64 : 1) * sizeof(uint32_t));
		}




	//Pawnful patterns are going to be re-ordered by occupation of the pawn region



	for(int j=0; j<6; j++)
	{

		tbgenData[thisNode]->kingPatternsSize[1][j][4] =  tbgenData[thisNode]->kingPatternsSize[1][j][4] + tbgenData[thisNode]->kingPatternsSize[1][j][3] + tbgenData[thisNode]->kingPatternsSize[1][j][2] + tbgenData[thisNode]->kingPatternsSize[1][j][1];
		tbgenData[thisNode]->kingPatternsSize[1][j][3] = tbgenData[thisNode]->kingPatternsSize[1][j][3] + tbgenData[thisNode]->kingPatternsSize[1][j][2] + tbgenData[thisNode]->kingPatternsSize[1][j][1];
		tbgenData[thisNode]->kingPatternsSize[1][j][2] = tbgenData[thisNode]->kingPatternsSize[1][j][2] + tbgenData[thisNode]->kingPatternsSize[1][j][1];
		tbgenData[thisNode]->kingPatternsSize[1][j][0] = 0;



		int count[2][4]; //number already processed by each pawn occupation

		memset(&(count[0]), 0, 8*sizeof(int));

		for(int l=0; l<2;l++)
		{


			tbgenData[thisNode]->kingPatterns[1][j][l] = (uint32_t*) numa_alloc_local(tbgenData[thisNode]->kingPatternsSize[1][j][4] * sizeof(uint32_t));
			if(j==0)
				tbgenData[thisNode]->kingPatternsInverse[1][j][l] = (uint32_t*) numa_alloc_local(2048 * sizeof(uint32_t));
			else
				tbgenData[thisNode]->kingPatternsInverse[1][j][l] = (uint32_t*) numa_alloc_local(131072 * sizeof(uint32_t));

			for(uint32_t k=0; k < tbgenData[thisNode]->kingPatternsSize[1][j][4]; k++)
			{
				uint64_t occupation = 0;
				uint32_t key = tempKingPatterns[1][j][l][k];
				occupation |= pdep(squareToSquareBB(key & 31), RIGHT_HALF);
				key >>= 5;
				occupation |= squareToSquareBB(key & 63);
				key >>= 6;
				occupation |= squareToSquareBB(key & 63);
				int inPawnRegion = popcnt(occupation & tbgenData[thisNode]->PAWN_REGION);
				tbgenData[thisNode]->kingPatterns[1][j][l][tbgenData[thisNode]->kingPatternsSize[1][j][inPawnRegion] + count[l][inPawnRegion]] = tempKingPatterns[1][j][l][k];
				tbgenData[thisNode]->kingPatternsInverse[1][j][l][tempKingPatterns[1][j][l][k]] =  tbgenData[thisNode]->kingPatternsSize[1][j][inPawnRegion] + count[l][inPawnRegion];
				count[l][inPawnRegion]++;
			}




		}
	}


	for(int i=0;i<2;i++)
			for(int j=0; j<6; j++)
				for(int k=0; k<2; k++)
				{
					free(tempKingPatterns[i][j][k]);
					free(tempKingPatternsInverse[i][j][k]);
				}

}

void fillKingPatterns2(int type, uint64_t whiteKingSquares, uint64_t blackKingSquares, uint64_t leadPieceSquares, uint32_t* tempKingPatterns[][6][2], uint32_t* tempKingPatternsInverse[][6][2], uint32_t otherKingPatternsSize[][6][5])
{

	uint64_t whiteKingLocation =  type ? RIGHT_HALF : (FIRST_OCTANT | FIRST_RAY);
	int whiteKingBits = nBits(popcnt(whiteKingLocation)-1);
	uint64_t whiteKingSquares2 = whiteKingSquares;


	//White to play

	while(whiteKingSquares2)
	{
		uint32_t squareEncoding = ctz(pext(whiteKingSquares2, whiteKingLocation));
		uint32_t square = pop_lsb(&whiteKingSquares2);
		int piece=0;
		uint64_t blackKingSquares2 = blackKingSquares & (~ (squareToSquareBB(square) | movegenData[thisNode]->kingAttacks[square]));
		while(blackKingSquares2)
		{
			uint32_t square2 = pop_lsb(&blackKingSquares2);
			tempKingPatterns[type][piece][0][tbgenData[thisNode]->kingPatternsSize[type][piece][0]] = squareEncoding + (1 << whiteKingBits) * square2;
			tempKingPatternsInverse[type][piece][0][squareEncoding + (1 << whiteKingBits) * square2] = tbgenData[thisNode]->kingPatternsSize[type][piece][0];
			tbgenData[thisNode]->kingPatternsSize[type][piece][0] = tbgenData[thisNode]->kingPatternsSize[type][piece][0]+1;
			uint64_t occupancy = squareToSquareBB(square) | squareToSquareBB(square2);
			int pawnOccupancy = popcnt(occupancy & tbgenData[thisNode]->PAWN_REGION);
			tbgenData[thisNode]->kingPatternsSize[type][piece][1 + pawnOccupancy] = tbgenData[thisNode]->kingPatternsSize[type][piece][1 + pawnOccupancy]+1;
		}


		for(piece = 1; piece < 5; piece++) // N to Q, side to play
		{
			uint64_t pieceSquares = leadPieceSquares & (~ (squareToSquareBB(square)));
			while(pieceSquares)
			{
				uint32_t pieceSquare = pop_lsb(&pieceSquares);
				uint64_t pieceAttacks=0;
				uint64_t occupancy = squareToSquareBB(square);
				switch(piece)
				{
				case 1:
					pieceAttacks = movegenData[thisNode]->knightAttacks[pieceSquare];
					break;
				case 2:
					pieceAttacks = movegenData[thisNode]->bishopAttacks[pieceSquare][pext(~((uint64_t) 0),movegenData[thisNode]->bishopMasks[pieceSquare])];
					break;
				case 3:
					pieceAttacks = movegenData[thisNode]->rookAttacks[pieceSquare][pext(~((uint64_t) 0),movegenData[thisNode]->rookMasks[pieceSquare])];
					break;
				case 4:
					pieceAttacks = movegenData[thisNode]->kingAttacks[pieceSquare];
					break;
				}
				occupancy |= squareToSquareBB(pieceSquare);
				blackKingSquares2 = blackKingSquares & ( ~ (occupancy | pieceAttacks | movegenData[thisNode]->kingAttacks[square]));
				while(blackKingSquares2)
				{
					uint32_t square2 = pop_lsb(&blackKingSquares2);
					tempKingPatterns[type][piece][0][tbgenData[thisNode]->kingPatternsSize[type][piece][0]] = squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare;
					tempKingPatternsInverse[type][piece][0][squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare] = tbgenData[thisNode]->kingPatternsSize[type][piece][0];
					tbgenData[thisNode]->kingPatternsSize[type][piece][0] = tbgenData[thisNode]->kingPatternsSize[type][piece][0]+1;
					uint64_t thisOccupancy = occupancy | squareToSquareBB(square2);
					int pawnOccupancy = popcnt(thisOccupancy & tbgenData[thisNode]->PAWN_REGION);
					tbgenData[thisNode]->kingPatternsSize[type][piece][1 + pawnOccupancy] = tbgenData[thisNode]->kingPatternsSize[type][piece][1 + pawnOccupancy]+1;
				}
			}

		}

		piece=5;
		uint64_t pieceSquares = leadPieceSquares & (~ (squareToSquareBB(square)));
		while(pieceSquares)
		{
			uint32_t pieceSquare = pop_lsb(&pieceSquares);
			uint64_t occupancy = squareToSquareBB(square);
			occupancy |= squareToSquareBB(pieceSquare);
			blackKingSquares2 = blackKingSquares & ~ (occupancy | movegenData[thisNode]->kingAttacks[square]);
			while(blackKingSquares2)
			{
				uint32_t square2 = pop_lsb(&blackKingSquares2);
				tempKingPatterns[type][piece][0][tbgenData[thisNode]->kingPatternsSize[type][piece][0]] = squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare;
				tempKingPatternsInverse[type][piece][0][squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare] = tbgenData[thisNode]->kingPatternsSize[type][piece][0];
				tbgenData[thisNode]->kingPatternsSize[type][piece][0] = tbgenData[thisNode]->kingPatternsSize[type][piece][0]+1;
				uint64_t thisOccupancy = occupancy | squareToSquareBB(square2);
				int pawnOccupancy = popcnt(thisOccupancy & tbgenData[thisNode]->PAWN_REGION);
				tbgenData[thisNode]->kingPatternsSize[type][piece][1 + pawnOccupancy] = tbgenData[thisNode]->kingPatternsSize[type][piece][1 + pawnOccupancy]+1;
			}
		}

	}

	//Black to play


	uint64_t blackKingSquares2 = blackKingSquares;

	while(blackKingSquares2)
	{
		uint32_t square2 = pop_lsb(&blackKingSquares2);
		int piece = 0;
		whiteKingSquares2 = whiteKingSquares & (~ (squareToSquareBB(square2) | movegenData[thisNode]->kingAttacks[square2]));
		while(whiteKingSquares2)
		{
			uint32_t squareEncoding = ctz(pext(whiteKingSquares2, whiteKingLocation));
			pop_lsb(&whiteKingSquares2);
			tempKingPatterns[type][piece][1][otherKingPatternsSize[type][piece][0]] = squareEncoding + (1 << whiteKingBits) * square2;
			tempKingPatternsInverse[type][piece][1][squareEncoding + (1 << whiteKingBits) * square2] = otherKingPatternsSize[type][piece][0];
			otherKingPatternsSize[type][piece][0] = otherKingPatternsSize[type][piece][0]+1;
		}

		for(piece=1; piece<5; piece++)
		{
			uint64_t pieceSquares = leadPieceSquares & (~ (squareToSquareBB(square2)));
			while(pieceSquares)
			{
				uint32_t pieceSquare = pop_lsb(&pieceSquares);
				uint64_t pieceAttacks=0;
				uint64_t occupancy = squareToSquareBB(square2);
				switch(piece)
				{
				case 1:
					pieceAttacks = movegenData[thisNode]->knightAttacks[pieceSquare];
					break;
				case 2:
					pieceAttacks = movegenData[thisNode]->bishopAttacks[pieceSquare][pext(~((uint64_t) 0),movegenData[thisNode]->bishopMasks[pieceSquare])];
					break;
				case 3:
					pieceAttacks = movegenData[thisNode]->rookAttacks[pieceSquare][pext(~((uint64_t) 0),movegenData[thisNode]->rookMasks[pieceSquare])];
					break;
				case 4:
					pieceAttacks = movegenData[thisNode]->kingAttacks[pieceSquare];
					break;
				}
				occupancy |= squareToSquareBB(pieceSquare);
				whiteKingSquares2 = whiteKingSquares & ( ~ (occupancy | pieceAttacks | movegenData[thisNode]->kingAttacks[square2]));
				while(whiteKingSquares2)
				{
					uint32_t squareEncoding = ctz(pext(whiteKingSquares2, whiteKingLocation));
					pop_lsb(&whiteKingSquares2);
					tempKingPatterns[type][piece][1][otherKingPatternsSize[type][piece][0]] = squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare;
					tempKingPatternsInverse[type][piece][1][squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare] = otherKingPatternsSize[type][piece][0];
					otherKingPatternsSize[type][piece][0] = otherKingPatternsSize[type][piece][0]+1;
				}
			}
		}
		piece=5;
		uint64_t pieceSquares = leadPieceSquares & (~ (squareToSquareBB(square2)));
		while(pieceSquares)
		{
			uint32_t pieceSquare = pop_lsb(&pieceSquares);
			uint64_t occupancy = squareToSquareBB(square2);
			occupancy |= squareToSquareBB(pieceSquare);
			whiteKingSquares2 = whiteKingSquares &  ~ (occupancy | movegenData[thisNode]->kingAttacks[square2]);
			while(whiteKingSquares2)
			{
				uint32_t squareEncoding = ctz(pext(whiteKingSquares2, whiteKingLocation));
				pop_lsb(&whiteKingSquares2);
				tempKingPatterns[type][piece][1][otherKingPatternsSize[type][piece][0]] = squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare;
				tempKingPatternsInverse[type][piece][1][squareEncoding + (1 << whiteKingBits) * square2 + 64 * (1 << whiteKingBits) * pieceSquare] = otherKingPatternsSize[type][piece][0];
				otherKingPatternsSize[type][piece][0] = otherKingPatternsSize[type][piece][0]+1;
			}
		}
	}

}

void fillPawnPatterns()
{
	for(uint8_t i=0; i<4; i++) //number of pawns minus 1
	{
		for(uint8_t j=0; j< min(3,i+2); j++) //number of black pawns
		{
			for(int k=0; k < 5*(i + 1) + 1; k++) //sum of pawn ranks
			{
				tbgenData[thisNode]->pawnPatterns[i][j][k] = (uint32_t*) numa_alloc_local(tbgenData[thisNode]->combinatorialCoefficients[i+1-j][48] * tbgenData[thisNode]->combinatorialCoefficients[j][48] * sizeof(uint32_t));
				tbgenData[thisNode]->pawnPatternsInverse[i][j][k] = (uint32_t*) numa_alloc_local((1 << (6 * (i+1))) * sizeof(uint32_t));
				tbgenData[thisNode]->pawnPatternsSize[i][j][k] = 0;
			}

			//Place pawns

			for(uint32_t l=0; l<tbgenData[thisNode]->combinatorialCoefficients[i+1-j][48]; l++)
			{
				uint64_t whitePawnOccupation = 0;
				int sumOfWhiteRanks = 0;
				int whiteIndex = tbgenData[thisNode]->genericCombinatorials[i+1-j][48][l];
				int newWhiteIndex = 0;
				if(i+1-j > 0)
				{
					for(int m=0; m<i+1-j;m++)
					{
						int thisPawn = whiteIndex % 48;
						whiteIndex /= 48;
						whitePawnOccupation |= squareToSquareBB(thisPawn);
						newWhiteIndex +=  ctz(pdep(squareToSquareBB(thisPawn), tbgenData[thisNode]->PAWN_REGION)) << (6 * m);
						sumOfWhiteRanks += thisPawn / 8;
					}
					if(popcnt(whitePawnOccupation) < i+1 - j)
						continue;
				}
				for(uint32_t n=0; n<tbgenData[thisNode]->combinatorialCoefficients[j][48]; n++)
				{
					uint64_t blackPawnOccupation = 0;
					int sumOfBlackRanks = 0;
					int blackIndex = tbgenData[thisNode]->genericCombinatorials[j][48][n];
					int newBlackIndex = 0;
					if(j>0)
					{
						for(int m=0; m<j; m++)
						{
							int thisPawn = blackIndex % 48;
							blackIndex /= 48;
							blackPawnOccupation |= squareToSquareBB(thisPawn);
							newBlackIndex += ctz(pdep(squareToSquareBB(thisPawn), tbgenData[thisNode]->PAWN_REGION)) << (6 * m);
							sumOfBlackRanks += 5 - (thisPawn/8);
						}
					}
					if(popcnt(whitePawnOccupation | blackPawnOccupation) == i+1)
					{
						uint32_t thisIndex = newWhiteIndex + (newBlackIndex << (6 * (i + 1 - j)));
						tbgenData[thisNode]->pawnPatterns[i][j][sumOfWhiteRanks + sumOfBlackRanks][tbgenData[thisNode]->pawnPatternsSize[i][j][sumOfWhiteRanks + sumOfBlackRanks]] = thisIndex;
						tbgenData[thisNode]->pawnPatternsInverse[i][j][sumOfWhiteRanks + sumOfBlackRanks][thisIndex] = tbgenData[thisNode]->pawnPatternsSize[i][j][sumOfWhiteRanks + sumOfBlackRanks];
						tbgenData[thisNode]->pawnPatternsSize[i][j][sumOfWhiteRanks + sumOfBlackRanks] += 1;
					}
				}
			}

			for(int k=0; k < 5*(i+1) + 1; k++)
				tbgenData[thisNode]->pawnPatternsBits[i][j][k] = nBits(tbgenData[thisNode]->pawnPatternsSize[i][j][k]-1);

		}
	}
}

uint64_t (*symmetryPawnful(int s))(uint64_t)
{
	if(s)
		return bbIdentity;
	else
		return bbFlipHorizontal;
}

uint64_t (*symmetryPawnless(int s))(uint64_t)
{
	switch(s)
	{
	case 0:
		return bbIdentity;
	case 1:
		return bbFlipHorizontal;
	case 2:
		return bbFlipVertical;
	case 3:
		return bbFlipDiag;
	case 4:
		return bbFlipAntiDiag;
	case 5:
		return bbRotate90;
	case 6:
		return bbRotate180;
	}

	return bbRotate270;
}

int dependencies(TBPattern* pattern, int* keys) //Tablebases that needs to be loaded to capture resets from current pattern
{
	//Dependencies by capture


	int count=0;


	for(int j=1; j<5; j++) //capturing a non-pawn; if side to play it may be with a pawn, and it may be a promotion
	{
		if(pattern->materialKey[1-pattern->sideToPlay][j])
		{
			uint8_t newKey[2][5];
			memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
			newKey[1-pattern->sideToPlay][j]-=1;
			if(isSymmetric(newKey))
			{
				keys[count++]=materialKeyIndex(newKey, pattern->sumOfRanks, 0);
			}
			else if(strongerOrEqual(newKey[0],newKey[1]))
			{
				keys[count++]=materialKeyIndex(newKey, pattern->sumOfRanks, 1 - pattern->sideToPlay);
			}
			else
			{
				uint8_t newNewKey[2][5];
				memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
				memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
				keys[count++]=materialKeyIndex(newNewKey, pattern->sumOfRanks, pattern->sideToPlay);
			}
		}
	}


	//Pawn captures a non-pawn
	for(int j=1; j<5; j++) //capturing a non-pawn; if side to play it may be with a pawn, and it may be a promotion
	{
		if(pattern->materialKey[1-pattern->sideToPlay][j] && pattern->materialKey[pattern->sideToPlay][0] && (pattern->sumOfRanks < (5*pattern->pawnful)))
		{
			uint8_t newKey[2][5];
			memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
			newKey[1-pattern->sideToPlay][j]-=1;
			if(isSymmetric(newKey))
			{
				keys[count++]=materialKeyIndex(newKey, pattern->sumOfRanks+1, 0);
			}
			else if(strongerOrEqual(newKey[0],newKey[1]))
			{
				keys[count++]=materialKeyIndex(newKey, pattern->sumOfRanks+1, 1 - pattern->sideToPlay);
			}
			else
			{
				uint8_t newNewKey[2][5];
				memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
				memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
				keys[count++]=materialKeyIndex(newNewKey, pattern->sumOfRanks+1, pattern->sideToPlay);
			}
		}
	}



	//capturing a pawn
	if(pattern->materialKey[1-pattern->sideToPlay][0])
	{
		uint8_t newKey[2][5];
		memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
		newKey[1-pattern->sideToPlay][0]-=1;
		if(pattern->pawnful > 1)
		{
			if(isSymmetric(newKey))
			{
				for(int k=max_int(0 , pattern->sumOfRanks - (pattern->pawnful-1)*5); ((pattern->sumOfRanks-k)>=0) & (k < 6) ; k++)
					keys[count++]=materialKeyIndex(newKey, pattern->sumOfRanks - k, 0);
			}
			else if(strongerOrEqual(newKey[0],newKey[1]))
			{
				for(int k=max_int(0 , pattern->sumOfRanks - (pattern->pawnful-1)*5); ((pattern->sumOfRanks-k)>=0) & (k < 6) & ((pattern->sumOfRanks-k) <= ((pattern->pawnful-1)*5)) ; k++)
								keys[count++]=materialKeyIndex(newKey, pattern->sumOfRanks - k, 1 - pattern->sideToPlay);
			}
			else
			{
				uint8_t newNewKey[2][5];
				memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
				memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
				for(int k=max_int(0 , pattern->sumOfRanks - (pattern->pawnful-1)*5); ((pattern->sumOfRanks-k)>=0) & (k < 6) & ((pattern->sumOfRanks-k) <= ((pattern->pawnful-1)*5)) ; k++)
					keys[count++]=materialKeyIndex(newNewKey, pattern->sumOfRanks - k, pattern->sideToPlay);
			}
		}
		else
		{
			if(isSymmetric(newKey))
			{
				keys[count++]=materialKeyIndex(newKey, -1, 0);
			}
			else if(strongerOrEqual(newKey[0],newKey[1]))
			{
				keys[count++]=materialKeyIndex(newKey, -1, 1 - pattern->sideToPlay);
			}
			else
			{
				uint8_t newNewKey[2][5];
				memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
				memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
				keys[count++]=materialKeyIndex(newNewKey, -1, pattern->sideToPlay);
			}
		}
	}

	qsort(keys, count, sizeof(int), compare);

	//pawn captures pawn
	if(pattern->materialKey[1-pattern->sideToPlay][0] && pattern->materialKey[pattern->sideToPlay][0] && (pattern->sumOfRanks >=4) && (pattern->sumOfRanks < (5*pattern->pawnful - 5)))
	{
		uint8_t newKey[2][5];
		memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
		newKey[1-pattern->sideToPlay][0]-=1;

		if(isSymmetric(newKey))
		{
			for(int k=max_int(0 , pattern->sumOfRanks - (pattern->pawnful-1)*5); ((1+pattern->sumOfRanks-k)>=0) & (k < 6) ; k++)
			{
				int addKey = materialKeyIndex(newKey, 1 + pattern->sumOfRanks - k, 0);
				if(find_index(addKey,keys,count) < 0)
					keys[count++]=addKey;
			}
		}
		else if(strongerOrEqual(newKey[0],newKey[1]))
		{
			for(int k=max_int(0 , pattern->sumOfRanks - (pattern->pawnful-1)*5); ((pattern->sumOfRanks-k)>=0) & (k < 6) & ((1+pattern->sumOfRanks-k) <= ((pattern->pawnful-1)*5)) ; k++)
			{
				int addKey = materialKeyIndex(newKey, 1 + pattern->sumOfRanks - k, 1-pattern->sideToPlay);
				if(find_index(addKey,keys,count) < 0)
					keys[count++]=addKey;
			}
		}
		else
		{
			uint8_t newNewKey[2][5];
			memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
			memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
			for(int k=max_int(0 , pattern->sumOfRanks - (pattern->pawnful-1)*5); ((pattern->sumOfRanks-k)>=0) & (k < 6) & ((1+pattern->sumOfRanks-k) <= ((pattern->pawnful-1)*5)) ; k++)
			{
				int addKey = materialKeyIndex(newNewKey, 1 + pattern->sumOfRanks - k, pattern->sideToPlay);
				if(find_index(addKey,keys,count) < 0)
					keys[count++]=addKey;
			}
		}


	}



	//letting a pawn go en passant then it being captured.
	if(pattern->materialKey[pattern->sideToPlay][0] && pattern->materialKey[1 - pattern->sideToPlay][0] && (pattern->sumOfRanks >=3) && (pattern->sumOfRanks < (5*pattern->pawnful - 6))) //one pawn has to be on rank 0 and one on rank 3
	{
		uint8_t newKey[2][5];
		memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
		newKey[pattern->sideToPlay][0]-=1;
		if(isSymmetric(newKey))
		{
			int addKey = materialKeyIndex(newKey, 1 + pattern->sumOfRanks, pattern->sideToPlay);
			if(find_index(addKey,keys,count) < 0)
				keys[count++] =addKey;
		}
		else if(strongerOrEqual(newKey[0],newKey[1]))
		{
			int addKey = materialKeyIndex(newKey, 1 + pattern->sumOfRanks, pattern->sideToPlay);
			if(find_index(addKey,keys,count) < 0)
				keys[count++] =addKey;
		}
		else
		{
			uint8_t newNewKey[2][5];
			memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
			memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
			int addKey = materialKeyIndex(newNewKey, 1 + pattern->sumOfRanks, 1-pattern->sideToPlay);
			if(find_index(addKey,keys,count) < 0)
				keys[count++] =addKey;
		}
	}

	//Dependencies by pawn promotion
	if(pattern->materialKey[pattern->sideToPlay][0] && (pattern->sumOfRanks > 4))
	{
		uint8_t newKey[2][5];
		memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
		newKey[pattern->sideToPlay][0]-=1;
		if(pattern->pawnful > 1)
		{
			for(int j=1; j<5; j++)
			{
				newKey[pattern->sideToPlay][j]+=1;
				if(isSymmetric(newKey))
				{
					keys[count++] = materialKeyIndex(newKey, pattern->sumOfRanks - 5, 0);
				}
				else if(strongerOrEqual(newKey[0], newKey[1]))
				{
					keys[count++] = materialKeyIndex(newKey, pattern->sumOfRanks - 5, 1 - pattern->sideToPlay);
				}
				else
				{
					uint8_t newNewKey[2][5];
					memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
					memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
					keys[count++] = materialKeyIndex(newNewKey, pattern->sumOfRanks - 5, pattern->sideToPlay);
				}

				newKey[pattern->sideToPlay][j]-=1;
			}
		}
		else
		{
			for(int j=1; j<5; j++)
			{
				newKey[pattern->sideToPlay][j]+=1;
				if(isSymmetric(newKey))
				{
					keys[count++] = materialKeyIndex(newKey, -1, 0);
				}
				else if(strongerOrEqual(newKey[0], newKey[1]))
				{
					keys[count++] = materialKeyIndex(newKey, -1, 1 - pattern->sideToPlay);
				}
				else
				{
					uint8_t newNewKey[2][5];
					memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
					memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
					keys[count++] = materialKeyIndex(newNewKey, -1, pattern->sideToPlay);
				}

				newKey[pattern->sideToPlay][j]-=1;
			}
		}
	}

	//Pawn captures and promote

	for(int j=1; j<5; j++)
	{
		if(pattern->materialKey[1-pattern->sideToPlay][j])
		{
			uint8_t newKey[2][5];
			memcpy(newKey, pattern->materialKey, 10*sizeof(uint8_t));
			newKey[1-pattern->sideToPlay][j]-=1;
			if(pattern->materialKey[pattern->sideToPlay][0] && (pattern->sumOfRanks > 4))
			{
				newKey[pattern->sideToPlay][0]-=1;
				if(pattern->pawnful > 1)
				{
					for(int k=1; k<5; k++)
					{
						newKey[pattern->sideToPlay][k]+=1;
						if(isSymmetric(newKey))
						{
							keys[count++] = materialKeyIndex(newKey, pattern->sumOfRanks - 5, 0);
						}
						else if(strongerOrEqual(newKey[0], newKey[1]))
						{
							keys[count++] = materialKeyIndex(newKey, pattern->sumOfRanks - 5, 1 - pattern->sideToPlay);
						}
						else
						{
							uint8_t newNewKey[2][5];
							memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
							memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
							keys[count++] = materialKeyIndex(newNewKey, pattern->sumOfRanks - 5, pattern->sideToPlay);
						}

						newKey[pattern->sideToPlay][k]-=1;
					}
				}
				else
				{
					for(int k=1; k<5; k++)
					{
						newKey[pattern->sideToPlay][k]+=1;
						if(isSymmetric(newKey))
						{
							keys[count++] = materialKeyIndex(newKey, -1, 0);
						}
						else if(strongerOrEqual(newKey[0], newKey[1]))
						{
							keys[count++] = materialKeyIndex(newKey, -1, 1 - pattern->sideToPlay);
						}
						else
						{
							uint8_t newNewKey[2][5];
							memcpy(newNewKey[0],newKey[1], 5 * sizeof(uint8_t));
							memcpy(newNewKey[1],newKey[0], 5 * sizeof(uint8_t));
							keys[count++] = materialKeyIndex(newNewKey, -1, pattern->sideToPlay);
						}

						newKey[pattern->sideToPlay][k]-=1;
					}
				}
			}
		}
	}



	//Dependencies by pawn pushing of 1 square
	if(pattern->materialKey[pattern->sideToPlay][0] && (pattern->sumOfRanks < (5 * pattern->pawnful)))
	{
		keys[count++] = materialKeyIndex(pattern->materialKey, pattern->sumOfRanks+1, pattern->symmetric ? 0 : (1 - pattern->sideToPlay));
	}

	//Dependencies by pawn pushing of 2 squares
	if(pattern->materialKey[pattern->sideToPlay][0] && (pattern->sumOfRanks < (5*pattern->pawnful - 4)))
	{
		keys[count++] = materialKeyIndex(pattern->materialKey, pattern->sumOfRanks+2, pattern->symmetric ? 0 : (1 - pattern->sideToPlay));
	}

	qsort(keys, count, sizeof(int), compare);


	/*
	printf("Working on file : %s ; Dependencies : ", pattern->pattern);
	for(int i=0; i<count; i++)
	{
		char response[20];
		materialKeyIndexInverse(response, keys[i]);
		printf("%s ; ",response);
	}
	printf("\n");
	*/

	return count;
}
