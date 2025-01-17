/*
 * tb.c
 *
 *  Created on: Dec 25, 2024
 *      Author: david
 */


#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "board.h"
#include "uci.h"
#include "tb.h"
#include "types.h"

const char mapping[6] = {'K', 'P', 'N', 'B', 'R', 'Q'};

const uint64_t fifteen = 15;

const uint64_t RIGHT_HALF = (fifteen << 4) + (fifteen << 12) + (fifteen << 20) + (fifteen << 28) + (fifteen << 36) + (fifteen << 44) + (fifteen << 52)+ (fifteen << 60);

const uint64_t FIRST_OCTANT = (16+32+64) + ((16+32)<<8)+(16 << 16);

const uint64_t ANTIDIAGONAL = ((uint64_t) 128) + (64 << 8) + (32 << 16) + (16 << 24) + (((uint64_t) 8) << 32) + (((uint64_t) 4) << 40) + (((uint64_t) 2) << 48) + (((uint64_t) 1) << 56);

const uint64_t DIAGONAL = ((uint64_t) 1) + (2 << 8) + (4 << 16) + (8 << 24) + (((uint64_t) 16) << 32) + (((uint64_t) 32) << 40) + (((uint64_t) 64) << 48) + (((uint64_t) 128) << 56);

const uint64_t FIRST_RAY = 128 + (64 << 8) + (32 << 16) + (16 << 24);

uint64_t SECOND_OCTANT, THIRD_OCTANT, FOURTH_OCTANT, FIFTH_OCTANT, SIXTH_OCTANT, SEVENTH_OCTANT, EIGHTH_OCTANT;

uint64_t SECOND_RAY, THIRD_RAY, FOURTH_RAY;

uint64_t UPRIGHTTRIANGLE, UPLEFTTRIANGLE, DOWNLEFTTRIANGLE, DOWNRIGHTTRIANGLE;

uint64_t SHALLOW_UPRIGHT_TRIANGLE, SHALLOW_DOWNLEFT_TRIANGLE, SHALLOW_DOWNRIGHT_TRIANGLE, SHALLOW_UPLEFT_TRIANGLE;

uint64_t PAWN_REGION;

uint32_t* pawnPatterns[4][3][21]; //pawnPatterns per number of pawns, number of pawns for Black, sum of ranks
uint32_t pawnPatternSizes[4][3][21];
uint64_t* pawnPatternInverse[4][3][21];

uint32_t* kingPatterns[2][5]; //for pawnless/pawnful; lead piece
uint32_t* kingPatternsInverse[2][5];
uint32_t kingPatternsSize[2][5];

int nThreads=30;

int inverseMapping[256];

uint32_t combinatorialMappings2[2048], combinatorialMappings3[65536], combinatorialMappings4[1048576];
uint32_t inverseCombinatorialMappings2[4096], inverseCombinatorialMappings3[262144], inverseCombinatorialMappings4[16777216];

uint32_t* genericCombinatorials[5][65];
uint32_t* genericCombinatorialsInverse[5][65];
uint32_t combinatorialCoefficients[5][65];

TBPattern* TBPatterns[2097512];

TBPattern** pawnfuls[5];
TBPattern** pawnless[5];

int totalPawnful[5], totalPawnless[5];

void initPatterns()
{
	char whiteMaterialPatterns[2000][5];
	char blackMaterialPatterns[2000][5];
	char materialPattern[2][5];

	for(int cardinality =2; cardinality < 7; cardinality++)
	{
		int nPieces = cardinality -2;
		totalPawnful[nPieces]=0;
		totalPawnless[nPieces]=0;

		pawnfuls[nPieces] = (TBPattern**) malloc(sizeof(TBPattern*));
		pawnless[nPieces] = (TBPattern**) malloc(sizeof(TBPattern*));


		for(int i=0;i<=nPieces>>1;i++)
		{
			int totalBlack = sumsTo(i, 5, 5, 0, (char*) blackMaterialPatterns);
			int totalWhite = sumsTo(nPieces - i, 5, 5, 0, (char*) whiteMaterialPatterns);
			for(int j=0; j< totalBlack; j++)
			{
				for(int k=0; k < totalWhite; k++)
				{
					if((i< nPieces-i ) || strongerOrEqual(whiteMaterialPatterns[k], blackMaterialPatterns[j]))
					{
						memcpy(&materialPattern[0],whiteMaterialPatterns[k], 5*sizeof(char));
						memcpy(&materialPattern[1],blackMaterialPatterns[j], 5*sizeof(char));
						char nPawns = whiteMaterialPatterns[k][0] + blackMaterialPatterns[j][0];
						for(char l= 5*nPawns; l >=0;  l--)
						{
							for(char us =0; us < 2; us++)
							{
								int key = materialKeyIndex(materialPattern, l - (nPawns ? 0 : 1), us);
								TBPattern pattern;
								memcpy(&(pattern.materialKey[0]), &materialPattern[0], 10*sizeof(char));
								pattern.sumOfRanks = l - (nPawns ? 0 : 1);
								pattern.sideToPlay = us;
								completeTBPattern(&pattern);
								printf("%d ; %d ; %d \n", pattern.symmetric, pattern.sideToPlay, key);
								if((!pattern.symmetric) || (!pattern.sideToPlay))
								{
									printf("In here\n");
									TBPatterns[key] = (TBPattern*) malloc(sizeof(TBPattern));
									memcpy(TBPatterns[key], &pattern, sizeof(TBPattern));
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
								}
							}
						}
					}
				}
			}
		}
	}

	SECOND_OCTANT = bbFlipAntiDiagonally(FIRST_OCTANT);
	THIRD_OCTANT = bbFlipVertically(SECOND_OCTANT);
	FOURTH_OCTANT = bbFlipVertically(FIRST_OCTANT);
	FIFTH_OCTANT = bbFlipHorizontally(FOURTH_OCTANT);
	SIXTH_OCTANT = bbFlipHorizontally(THIRD_OCTANT);
	SEVENTH_OCTANT = bbFlipHorizontally(SECOND_OCTANT);
	EIGHTH_OCTANT = bbFlipHorizontally(FIRST_OCTANT);
	SECOND_RAY = bbFlipVertically(FIRST_RAY);
	THIRD_RAY = bbFlipHorizontally(SECOND_RAY);
	FOURTH_RAY = bbFlipVertically(THIRD_RAY);
	UPRIGHTTRIANGLE = ANTIDIAGONAL | SECOND_OCTANT | THIRD_OCTANT | FOURTH_OCTANT | FIFTH_OCTANT | SECOND_RAY;
	UPLEFTTRIANGLE = bbFlipHorizontally(UPRIGHTTRIANGLE);
	DOWNLEFTTRIANGLE = bbFlipVertically(UPLEFTTRIANGLE);
	DOWNRIGHTTRIANGLE = bbFlipVertically(UPRIGHTTRIANGLE);
	PAWN_REGION = RANK_BB[1] | RANK_BB[2] | RANK_BB[3] | RANK_BB[4] | RANK_BB[5] | RANK_BB[6];
	SHALLOW_UPRIGHT_TRIANGLE = UPRIGHTTRIANGLE & (~ ANTIDIAGONAL);
	SHALLOW_DOWNLEFT_TRIANGLE = DOWNLEFTTRIANGLE & (~ ANTIDIAGONAL);
	SHALLOW_UPLEFT_TRIANGLE = UPLEFTTRIANGLE & (~ DIAGONAL);
	SHALLOW_DOWNRIGHT_TRIANGLE = DOWNRIGHTTRIANGLE & (~ DIAGONAL);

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

int combinatorial(int k, int n)
{
	if(k==0)
		return 1;

	return (combinatorial(k-1,n-1)*n)/k;
}

int power(int k, int n)
{
	if(n==0)
		return 1;
	int res=power(k,n/2);
	return res*res*(n % 2 ? k : 1);
}

int createCombinatorials(int k,int n, int offset, uint32_t base, uint32_t tail, uint32_t depth, int level)
{
	if(level==1)
	{
		combinatorialCoefficients[k][n] = combinatorial(k,n);
		genericCombinatorials[k][n]=(uint32_t *) malloc(combinatorialCoefficients[k][n]*sizeof(uint32_t));
		genericCombinatorialsInverse[k][n]=(uint32_t *) malloc(power(n,k)*sizeof(uint32_t));
	}

	int m=offset;
	if(level==k)
	{
		for(int i=base; i<n; i++)
		{

			genericCombinatorials[k][n][m]=tail + depth*i;
			genericCombinatorialsInverse[k][n][tail + depth*i] = m;
			m++;
		}
	}
	else
	{
		for(int i=base; i<n; i++)
			m = createCombinatorials(k, n, m, i+1, tail + depth * i, depth * n, level+1);
	}


	return m;

}

void initCombinatorials()
{
	int k=0;
	int l=0;
	int m=0;
	for(int i=0;i<64;i++)
		for(int j=i+1;j<64;j++)
		{
			combinatorialMappings2[k]=i+(j<<6);
			inverseCombinatorialMappings2[combinatorialMappings2[k]] = k;
			for(int n=j+1;n<64;n++)
			{
				combinatorialMappings3[l]=i+(j<<6)+(n<<12);
				inverseCombinatorialMappings3[combinatorialMappings3[l]] = l;
				for(int o=n+1; o<64; o++)
				{
					combinatorialMappings4[m]=i+(j<<6)+(n<<12)+(o<<18);
					inverseCombinatorialMappings4[combinatorialMappings4[m]]=m;
					m++;
				}
				l++;
			}
			k++;
		}

	createCombinatorials(2, 62, 0, 0, 0, 1, 1);
	createCombinatorials(2, 61, 0, 0, 0, 1, 1);
	createCombinatorials(2, 60, 0, 0, 0, 1, 1);
	createCombinatorials(3, 62, 0, 0, 0, 1, 1);
	createCombinatorials(3, 61, 0, 0, 0, 1, 1);
	createCombinatorials(4, 62, 0, 0, 0, 1, 1);
	createCombinatorials(2, 48, 0, 0, 0, 1, 1);
	createCombinatorials(2, 47, 0, 0, 0, 1, 1);
	createCombinatorials(2, 48, 0, 0, 0, 1, 1);
	createCombinatorials(3, 48, 0, 0, 0, 1, 1);
	createCombinatorials(3, 47, 0, 0, 0, 1, 1);
	createCombinatorials(4, 48, 0, 0, 0, 1, 1);
	createCombinatorials(4, 47, 0, 0, 0, 1, 1);
}




void materialPattern(TBPattern* res , Board* b)
{
	res->pawnful = (popcnt(b->pieces[1][0] | b->pieces[1][1]));
	res->cardinality = popcnt(b->allPieces[0] | b->allPieces[1]);
	res->blackCardinality = popcnt(b->allPieces[1]);
	res->sumOfRanks = -1;
	res->symmetric = 1;
	res->sideToPlay = b->us;

	for(int i=0; i<2; i++)
	{
		for(int j=4; j>=0;j--)
		{
			res->materialKey[i][j] = (char) popcnt(b->pieces[j+1][i]);
		}
	}
	if(res->pawnful)
		for(int i=0; i<2; i++)
			for(int k=0;k<6;k++)
				res->sumOfRanks += (char) popcnt(b->pieces[1][i] & RANK_BB[k+1]);


	printMaterialPattern(res->pattern, res->materialKey, res->sumOfRanks, res->sideToPlay);
	for(int i=0; i<5; i++)
	{
		if(res->materialKey[0][i] != res->materialKey[1][i])
		{
			res->symmetric = 0;
			return;
		}
	}
}

int TBKey(Board* b)
{
	char materialKey[2][5];
	char sumOfRanks = -1;
	for(int i=0; i<2; i++)
	{
		for(int j=4; j>=0;j--)
		{
			materialKey[i][j] = (char) popcnt(b->pieces[j+1][i]);
		}
	}
	if(materialKey[0][0] + materialKey[1][0])
		for(int i=0; i<2; i++)
			for(int k=0;k<6;k++)
				sumOfRanks += (char) popcnt(b->pieces[1][i] & RANK_BB[k+1]);

	return materialKeyIndex(materialKey, sumOfRanks, b->us);
}


void printMaterialPattern(char* res, char materialKey[2][5], char sumOfRanks, char sideToPlay)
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

int materialKeyIndex(const char materialKey[2][5], char sumOfRanks, char sideToPlay)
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
		*(ptr++) = '_';
		if(sumOfRanks >= 10)
		{
			*(ptr++) = (index / 10) + '0';
			*(ptr++) = (index % 10) + '0';
		}
		else
			*(ptr++) =  index + '0';

	}
	*(ptr++) = sideToPlay ? 'b' : 'w';
	(*ptr)='\0';
}

void completeTBPattern(TBPattern* res)
{
	res->pawnful = res->materialKey[0][0] + res->materialKey[1][0];
	res->symmetric=1;
	res->cardinality=0;
	for(int j=0;j<5;j++)
	{
		res->cardinality += res->materialKey[0][j] + res->materialKey[1][j];
		res->blackCardinality += res->materialKey[1][j];
		if(res->materialKey[0][j] != res->materialKey[1][j])
			res->symmetric=0;
	}

	printMaterialPattern(res->pattern, res->materialKey, res->sumOfRanks, res->sideToPlay);
	res->nLegal=0;
	res->nIndex = fileSize(res);
	fillSlowIndexStructure(res);
}


int enumerateTBPatterns(TBPattern* patterns, int cardinality)
{
	char whiteMaterialPatterns[2000][5];
	char blackMaterialPatterns[2000][5];
	int nPieces = cardinality -2;

	int total=0;
	for(int i=0;i<=nPieces>>1;i++)
	{
		int totalBlack = sumsTo(i, 5, 5, 0, (char*) blackMaterialPatterns);
		int totalWhite = sumsTo(nPieces - i, 5, 5, 0, (char*) whiteMaterialPatterns);
		for(int j=0; j< totalBlack; j++)
		{
			for(int k=0; k < totalWhite; k++)
			{
				if((i< nPieces-i ) || strongerOrEqual(whiteMaterialPatterns[k], blackMaterialPatterns[j]))
				{
					memcpy(&(patterns[total].materialKey[0]), whiteMaterialPatterns[k], 5*sizeof(char));
					memcpy(&(patterns[total].materialKey[1]), blackMaterialPatterns[j], 5*sizeof(char));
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
	uint64_t res = pattern->symmetric ? 1 : 2; //side to move
	if(pattern->pawnful)
		res<<=11; //white king in rightmost half; black king anywhere
	else
		res<<=9; //king patterns

	for(int i=0; i<2; i++)
		for(int j=0; j<5;j++)
		{
			switch(pattern->materialKey[i][j])
			{
			case 0:
				break;
			case 1:
				res<<=6;
				break;
			case 2:
				res<<=11;
				break;
			case 3:
				res<<=16;
				break;
			case 4:
				res<<=20;
				break;
			}
		}
	return res;
}

uint64_t boardToIndexPawnlessGeneric(Board* board, TBPattern* pattern, int (*symmetry)(int))
{
	uint64_t res=0;
	int loc=0;

	if(!pattern->symmetric)
	{
			res = board->us;
			loc += 1;
	}

	uint64_t whiteKingSquare = symmetry(squareBBToSquare(board->pieces[0][0]));
	uint64_t blackKingSquare = symmetry(squareBBToSquare(board->pieces[0][1]));

	//res |= (inverseKingPatterns[whiteKingSquare + (blackKingSquare << 6)]) << loc;

	for(int i=0; i<2; i++)
		for(int j=1;j<5;j++)
		{
			uint64_t bb;
			int a,b,c,d;
			int card = pattern->materialKey[i][j];
			switch(card)
			{
			case 0:
				break;
			case 1:
				res |= symmetry(squareBBToSquare(board->pieces[j+1][i])) << loc;
				loc +=6;
				break;
			case 2:
				bb = board->pieces[j+1][i];
				a=symmetry(pop_lsb(&bb));
				b=symmetry(pop_lsb(&bb));
				bb = squareToSquareBB(a) | squareToSquareBB(b);
				a = pop_lsb(&bb);
				b = pop_lsb(&bb);
				res |= inverseCombinatorialMappings2[a+(b<<6)] << loc;
				loc += 11;
				break;
			case 3:
				bb = board->pieces[j+1][i];
				a=symmetry(pop_lsb(&bb));
				b=symmetry(pop_lsb(&bb));
				c=symmetry(pop_lsb(&bb));
				bb = squareToSquareBB(a) | squareToSquareBB(b) | squareToSquareBB(c);
				a = pop_lsb(&bb);
				b = pop_lsb(&bb);
				c = pop_lsb(&bb);
				res |= inverseCombinatorialMappings3[a+(b<<6)+(c<<12)] << loc;
				loc += 16;
				break;
			case 4:
				bb = board->pieces[j+1][i];
				a=symmetry(pop_lsb(&bb));
				b=symmetry(pop_lsb(&bb));
				c=symmetry(pop_lsb(&bb));
				d=symmetry(pop_lsb(&bb));
				bb = squareToSquareBB(a) | squareToSquareBB(b) | squareToSquareBB(c) | squareToSquareBB(d);
				a = pop_lsb(&bb);
				b = pop_lsb(&bb);
				c = pop_lsb(&bb);
				d = pop_lsb(&bb);
				res |= inverseCombinatorialMappings4[a+(b<<6)+(c<<12)+(d<<18)] << loc;
				loc += 20;
				break;
			}
		}


	return res;
}

uint64_t boardToIndexPawnfulGeneric(Board* board, TBPattern* pattern, int (*symmetry)(int))
{
	uint64_t res=0;
	int loc=0;

	if(!pattern->symmetric)
	{
			res |= board->us;
			loc += 1;
	}

	uint64_t whiteKingSquare = squareBBToSquare((pext(squareToSquareBB(symmetry(squareBBToSquare(board->pieces[0][0]))), RIGHT_HALF)));
	res |= whiteKingSquare;
	loc += 5;
	res |= symmetry(squareBBToSquare(board->pieces[0][1])) << loc;
	loc += 6;
	for(int i=0; i<2; i++)
		for(int j=0;j<5;j++)
		{
			uint64_t bb;
			int a,b,c,d;
			int card = pattern->materialKey[i][j];
			switch(card)
			{
			case 0:
				break;
			case 1:
				res |= symmetry(squareBBToSquare(board->pieces[j+1][i])) << loc;
				loc +=6;
				break;
			case 2:
				bb = board->pieces[j+1][i];
				a=symmetry(pop_lsb(&bb));
				b=symmetry(pop_lsb(&bb));
				bb = squareToSquareBB(a) | squareToSquareBB(b);
				a = pop_lsb(&bb);
				b = pop_lsb(&bb);
				res |= inverseCombinatorialMappings2[a+(b<<6)] << loc;
				loc += 11;
				break;
			case 3:
				bb = board->pieces[j+1][i];
				a=symmetry(pop_lsb(&bb));
				b=symmetry(pop_lsb(&bb));
				c=symmetry(pop_lsb(&bb));
				bb = squareToSquareBB(a) | squareToSquareBB(b) | squareToSquareBB(c);
				a = pop_lsb(&bb);
				b = pop_lsb(&bb);
				c = pop_lsb(&bb);
				res |= inverseCombinatorialMappings3[a+(b<<6)+(c<<12)] << loc;
				loc += 16;
				break;
			case 4:
				bb = board->pieces[j+1][i];
				a=symmetry(pop_lsb(&bb));
				b=symmetry(pop_lsb(&bb));
				c=symmetry(pop_lsb(&bb));
				d=symmetry(pop_lsb(&bb));
				bb = squareToSquareBB(a) | squareToSquareBB(b) | squareToSquareBB(c) | squareToSquareBB(d);
				a = pop_lsb(&bb);
				b = pop_lsb(&bb);
				c = pop_lsb(&bb);
				d = pop_lsb(&bb);
				res |= inverseCombinatorialMappings4[a+(b<<6)+(c<<12)+(d<<18)] << loc;
				loc += 20;
				break;
			}
		}


	return res;
}

uint64_t boardToIndexPawnless(Board* board, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)))
{
	if(board->pieces[0][0] & FIRST_OCTANT)
		return boardToIndexGeneric(board, pattern, squareIdentity);
	if(board->pieces[0][0] & SECOND_OCTANT)
		return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
	if(board->pieces[0][0] & THIRD_OCTANT)
			return boardToIndexGeneric(board, pattern, squareRotate90);
	if(board->pieces[0][0] & FOURTH_OCTANT)
				return boardToIndexGeneric(board, pattern, squareFlipVertical);
	if(board->pieces[0][0] & FIFTH_OCTANT)
					return boardToIndexGeneric(board, pattern, squareRotate180);
	if(board->pieces[0][0] & SIXTH_OCTANT)
						return boardToIndexGeneric(board, pattern, squareFlipDiag);
	if(board->pieces[0][0] & SEVENTH_OCTANT)
							return boardToIndexGeneric(board, pattern, squareRotate270);

	if(board->pieces[0][0] & FIRST_RAY)
	{
		if(board->pieces[0][1] & SHALLOW_UPRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareIdentity);
		else if(board->pieces[0][1] & SHALLOW_DOWNLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
		else
		{
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = board->pieces[j][i] & (SHALLOW_UPRIGHT_TRIANGLE);
					uint64_t lowerLeftPieces = board->pieces[j][i] & (SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareFlipAntiDiag);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = squareFlipAntiDiag(pop_lsb(&upperRightPieces));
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

	if(board->pieces[0][0] & SECOND_RAY)
	{
		if(board->pieces[0][1] & SHALLOW_DOWNRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipVertical);
		else if(board->pieces[0][1] & SHALLOW_UPLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareRotate90);
		else
		{
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = board->pieces[j][i] & (SHALLOW_DOWNRIGHT_TRIANGLE);
					uint64_t lowerLeftPieces = board->pieces[j][i] & (SHALLOW_UPLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareRotate90);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = squareFlipAntiDiag(pop_lsb(&upperRightPieces));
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

	if(board->pieces[0][0] & THIRD_RAY)
	{
		if(board->pieces[0][1] & SHALLOW_UPRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipDiag);
		else if(board->pieces[0][1] & SHALLOW_DOWNLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareRotate180);
		else
		{
			for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = board->pieces[j][i] & (SHALLOW_UPRIGHT_TRIANGLE);
					uint64_t lowerLeftPieces = board->pieces[j][i] & (SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return boardToIndexGeneric(board, pattern, squareRotate180);
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = squareFlipAntiDiag(pop_lsb(&upperRightPieces));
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

	if(board->pieces[0][0] & FOURTH_RAY)
	{
		if(board->pieces[0][1] & SHALLOW_UPLEFT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
		else if(board->pieces[0][1] & SHALLOW_DOWNRIGHT_TRIANGLE)
			return boardToIndexGeneric(board, pattern, squareRotate270);
		else
		{
			{
				for(int i=0; i<2; i++)
					for(int j=2;j<6;j++)
					{
						uint64_t upperRightPieces = board->pieces[j][i] & (SHALLOW_UPRIGHT_TRIANGLE);
						uint64_t lowerLeftPieces = board->pieces[j][i] & (SHALLOW_DOWNLEFT_TRIANGLE);
						while(lowerLeftPieces)
						{
							if(!upperRightPieces)
								return boardToIndexGeneric(board, pattern, squareRotate270);
							int square = pop_lsb(&lowerLeftPieces);
							int visAvis = squareFlipAntiDiag(pop_lsb(&upperRightPieces));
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
	}

	//Case left was eight octant

	return boardToIndexGeneric(board, pattern, squareFlipHorizontal);

}

uint64_t boardToIndexPawnful(Board* board, TBPattern* pattern, uint64_t (*boardToIndexGeneric) (Board*, TBPattern*, int (*)(int)))
{
	if(board->pieces[0][0] & RIGHT_HALF)
		return boardToIndexGeneric(board, pattern, squareIdentity);

	return boardToIndexGeneric(board, pattern, squareFlipHorizontal);
}


int indexToBoardPawnless(uint64_t index, Board* board, TBPattern* pattern)
{

	uint64_t current = index;

	if(!pattern->symmetric)
	{
		board->us = current&1;
		current >>=1;
	}
	else
		board->us = 0;



	if((current&511) > 461)
		return 0;

	//int kingSquares = kingPatterns[current&511];
	int kingSquares = 0;

	current >>= 9;

	board->pieces[0][0] = squareToSquareBB(kingSquares&63);

	kingSquares >>= 6;

	board->pieces[0][1] = squareToSquareBB(kingSquares);


	for(int i=0; i<2; i++)
	{
		board->pieces[1][i] = 0;
		for(int j=1;j<5;j++)
		{
			int occupation;
			switch(pattern->materialKey[i][j])
			{
			case 0:
				board->pieces[j+1][i] = 0;
				break;
			case 1:
				board->pieces[j+1][i] = squareToSquareBB(current&63);
				current >>= 6;
				break;
			case 2:
				if((current&2047) > 2015)
					return 0;
				occupation = combinatorialMappings2[current&2047];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 11;
				break;
			case 3:
				if((current&65535) > 41663)
					return 0;
				occupation = combinatorialMappings3[current&65535];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 16;
				break;
			case 4:
				if((current&1048575) > 635375)
					return 0;
				occupation = combinatorialMappings4[current&1048575];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 20;
				break;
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

	uint64_t occupation = board->allPieces[0] | board->allPieces[1];

	//Check for collisions
	if(popcnt(occupation) != pattern->cardinality + 2)
		return 0;

	//Only allow one version of symmetry along the antidiagnoal if both kings are on it
	//In a specific piece order, the highest one on the upper right must come before the lower one on the lower right.



	if((board->pieces[0][0] & FIRST_RAY) && (board->pieces[0][1] & ANTIDIAGONAL))
	{
		for(int i=0; i<2; i++)
				for(int j=2;j<6;j++)
				{
					uint64_t upperRightPieces = board->pieces[j][i] & (SHALLOW_UPRIGHT_TRIANGLE);
					uint64_t lowerLeftPieces = board->pieces[j][i] & (SHALLOW_DOWNLEFT_TRIANGLE);
					while(lowerLeftPieces)
					{
						if(!upperRightPieces)
							return 0;
						int square = pop_lsb(&lowerLeftPieces);
						int visAvis = squareFlipAntiDiag(pop_lsb(&upperRightPieces));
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

	//Check legality of position

	//Side not to move is not in check
	if(checkers(board, 1 - board->us))
			return 0;

	//Check physicality of the position



	board->checkers = checkers(board, board->us);

	//No more than two checkers and no more than one checker per movement type



	int checkers = board->checkers;
	int kingSquare = squareBBToSquare(board->pieces[0][board->us]);



	if(popcnt(checkers) > 2)
		return 0;

	if(popcnt(checkers&knightAttacks[kingSquare]) > 2)
		return 0;

	if(popcnt(checkers&rookAttacks[kingSquare][pext(occupation, rookMasks[kingSquare])]) > 1)
		return 0;

	if(popcnt(checkers&bishopAttacks[kingSquare][pext(occupation, bishopMasks[kingSquare])]) > 1)
		return 0;


	return 1;
}

int indexToBoardPawnful(uint64_t index, Board* board, TBPattern* pattern)
{


	uint64_t current = index;

	if(!pattern->symmetric)
	{
		board->us = current&1;
		current >>=1;
	}
	else
		board->us = 0;



	board->pieces[0][0] = pdep(squareToSquareBB(current&31), RIGHT_HALF);
	current >>= 5;


	board->pieces[0][1] = squareToSquareBB(current&63);

	current >>= 6;

	//Place pawns

	for(int i=0; i<2; i++)
	{
		for(int j=0;j<5;j++)
		{
			int occupation;
			switch(pattern->materialKey[i][j])
			{
			case 0:
				board->pieces[j+1][i] = 0;
				break;
			case 1:
				board->pieces[j+1][i] = squareToSquareBB(current&63);
				current >>= 6;
				break;
			case 2:
				if((current&2047) > 2015)
					return 0;
				occupation = combinatorialMappings2[current&2047];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 11;
				break;
			case 3:
				if((current&65535) > 41663)
					return 0;
				occupation = combinatorialMappings3[current&65535];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 16;
				break;
			case 4:
				if((current&1048575) > 635375)
					return 0;
				occupation = combinatorialMappings4[current&1048575];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 20;
				break;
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

	uint64_t occupation = board->allPieces[0] | board->allPieces[1];

	//Check for collisions
	if(popcnt(occupation) != pattern->cardinality + 2)
		return 0;

	//Check that pawns are where they should be
	if((board->pieces[1][0] | board->pieces[1][1]) & (~ PAWN_REGION))
		return 0;

	//Check legality of position

	//Side not to move is not in check
	if(checkers(board, 1 - board->us))
			return 0;


	board->checkers = checkers(board, board->us);

	//Check physicality of the position

	//No more than two checkers and no more than one checker per movement type



	int checkers = board->checkers;
	int kingSquare = squareBBToSquare(board->pieces[0][board->us]);



	if(popcnt(checkers) > 2)
		return 0;

	if(popcnt(checkers&knightAttacks[kingSquare]) > 2)
		return 0;

	if(popcnt(checkers&rookAttacks[kingSquare][pext(occupation, rookMasks[kingSquare])]) > 1)
		return 0;

	if(popcnt(checkers&bishopAttacks[kingSquare][pext(occupation, bishopMasks[kingSquare])]) > 1)
		return 0;

	// If a pawn checks it is the only checker

	if(popcnt(checkers) == 2 && (checkers & board->pieces[0][1-board->us]))
		return 0;



	return 1;
}


void safeIndexToBoardPawnless(uint64_t index, Board* board, TBPattern* pattern)
{


	uint64_t current = index;

	if(!pattern->symmetric)
	{
		board->us = current&1;
		current >>=1;
	}
	else
		board->us = 0;


	//int kingSquares = kingPatterns[current&511];
	int kingSquares = 0;

	current >>= 9;

	board->pieces[0][0] = squareToSquareBB(kingSquares&63);

	kingSquares >>= 6;

	board->pieces[0][1] = squareToSquareBB(kingSquares);


	for(int i=0; i<2; i++)
	{
		board->pieces[1][i] = 0;
		for(int j=1;j<5;j++)
		{
			int occupation;
			switch(pattern->materialKey[i][j])
			{
			case 0:
				board->pieces[j+1][i] = 0;
				break;
			case 1:
				board->pieces[j+1][i] = squareToSquareBB(current&63);
				current >>= 6;
				break;
			case 2:
				occupation = combinatorialMappings2[current&2047];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 11;
				break;
			case 3:
				occupation = combinatorialMappings3[current&65535];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 16;
				break;
			case 4:
				occupation = combinatorialMappings4[current&1048575];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 20;
				break;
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

	board->checkers = checkers(board, board->us);

}

void safeIndexToBoardPawnful(uint64_t index, Board* board, TBPattern* pattern)
{


	uint64_t current = index;

	if(!pattern->symmetric)
	{
		board->us = current&1;
		current >>=1;
	}
	else
		board->us = 0;

	board->pieces[0][0] = pdep(squareToSquareBB(current&31), RIGHT_HALF);
	current >>= 5;


	board->pieces[0][1] = squareToSquareBB(current&63);

	current >>= 6;

	//Place pawns

	for(int i=0; i<2; i++)
	{
		for(int j=0;j<5;j++)
		{
			int occupation;
			switch(pattern->materialKey[i][j])
			{
			case 0:
				board->pieces[j+1][i] = 0;
				break;
			case 1:
				board->pieces[j+1][i] = squareToSquareBB(current&63);
				current >>= 6;
				break;
			case 2:
				occupation = combinatorialMappings2[current&2047];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 11;
				break;
			case 3:
				occupation = combinatorialMappings3[current&65535];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 16;
				break;
			case 4:
				occupation = combinatorialMappings4[current&1048575];
				board->pieces[j+1][i] = squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation&63);
				occupation >>= 6;
				board->pieces[j+1][i] |= squareToSquareBB(occupation);
				current >>= 20;
				break;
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

	board->checkers = checkers(board, board->us);

}


void* threadCountLegalPositionsPawnless(void* arg)
{
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) arg;
	Board board;
	for(uint64_t i=data->startIndex; i<data->startIndex+data->nPositions; i++)
	{
		if(indexToBoardPawnless(i, &board, data->pattern))
		{
			data->nLegal+=1;
		}
	}

	return NULL;
}

void* threadCountLegalPositionsPawnful(void* arg)
{
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) arg;
	Board board;
	for(uint64_t i=data->startIndex; i<data->startIndex+data->nPositions; i++)
	{
		if(indexToBoardPawnful(i, &board, data->pattern))
		{
			data->nLegal+=1;
		}
	}

	return NULL;
}

void* threadPrintLegalPositionsPawnless(void* arg)
{
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) arg;
	Position p;
	char response[8192];
	for(uint64_t i=data->startIndex; i<data->startIndex+data->nPositions; i++)
	{
		if(indexToBoardPawnless(i, &(p.board), data->pattern))
		{
			data->nLegal+=1;
			posToFen(&p, 1, response);
			printf("%s\n", response);
		}
	}

	return NULL;
}

void* threadPrintLegalPositionsPawnful(void* arg)
{
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) arg;
	Position p;
	char response[8192];
	for(uint64_t i=data->startIndex; i<data->startIndex+data->nPositions; i++)
	{
		if(indexToBoardPawnful(i, &(p.board), data->pattern))
		{
			data->nLegal+=1;
			posToFen(&p, 1, response);
			printf("%s\n", response);
		}
	}

	return NULL;
}


void countLegalPositions(TBPattern* pattern)
{
	pattern->nLegal=0;
	pthread_t* threads = malloc(nThreads * sizeof(pthread_t));

	uint64_t indexPerThread = pattern->nIndex/nThreads;
	uint64_t residual = pattern->nIndex % nThreads;
	struct threadCountLegalPositionsArguments* data = (struct threadCountLegalPositionsArguments*) malloc(nThreads * sizeof(struct threadCountLegalPositionsArguments));
	for(uint64_t i=0; i< residual; i++)
	{
		(data+i)->startIndex = ((uint64_t) i) * (indexPerThread+1);
		(data+i)->nPositions = indexPerThread + 1;
		(data+i)->pattern = pattern;
		(data+i)->nLegal=0;
	}
	for(uint64_t i=residual; i < (uint64_t) nThreads; i++)
	{
		(data+i)->startIndex = residual * (indexPerThread+1) + (((uint64_t) i)-residual) * indexPerThread;
		(data+i)->nPositions = indexPerThread;
		(data+i)->pattern = pattern;
		(data+i)->nLegal=0;
	}

	for(int i=0;i<nThreads;i++)
	{
		pthread_create(threads+i, NULL, pattern->pawnful ? threadCountLegalPositionsPawnful : threadCountLegalPositionsPawnless, (void*) (data+i));
	}

	for(int i=0;i<nThreads;i++)
	{
		pthread_join(threads[i], NULL);
	}

	for(int i=0; i<nThreads;i++)
	{
		pattern->nLegal += (data+i)->nLegal;
	}


	free(threads);
	free(data);

}

void fillSlowIndexStructure(TBPattern* pattern)
{
	if(pattern->pawnful)
	{
		uint64_t res=8, res1=24; //white King in 1st/8th rank, white king in 2nd to 7th rank
		uint64_t nPiecesPlaced=0, nPiecesPlaced1=1;

		//now place pawns

		for(int i=0; i<2; i++)
		{
				switch(pattern->materialKey[i][0])
				{
				case 0:
					break;
				case 1:
					res*=48-nPiecesPlaced;
					res1*=48-nPiecesPlaced1;
					nPiecesPlaced+=1;
					nPiecesPlaced1+=1;
					break;
				case 2:
					res*=(48-nPiecesPlaced)*(47-nPiecesPlaced)/2;
					res1*=(48-nPiecesPlaced1)*(47-nPiecesPlaced1)/2;
					nPiecesPlaced+=2;
					nPiecesPlaced1+=2;
					break;
				case 3:
					res*=(48-nPiecesPlaced)*(47-nPiecesPlaced)*(46-nPiecesPlaced)/6;
					res1*=(48-nPiecesPlaced1)*(47-nPiecesPlaced1)*(46-nPiecesPlaced1)/6;
					nPiecesPlaced+=3;
					nPiecesPlaced1+=3;
					break;
				case 4:
					res*=(48-nPiecesPlaced)*(47-nPiecesPlaced)*(46-nPiecesPlaced)*(45-nPiecesPlaced)/24;
					res1*=(48-nPiecesPlaced1)*(47-nPiecesPlaced1)*(46-nPiecesPlaced1)*(45-nPiecesPlaced1)/24;
					nPiecesPlaced+=4;
					nPiecesPlaced1+=4;
					break;
				}
		}


		//now place the rest

		res *= (64-nPiecesPlaced1); //black king
		res1 *= (64-nPiecesPlaced1); //black king
		nPiecesPlaced1+=1;

		for(int i=0; i<2; i++)
			for(int j=1; j<5;j++)
			{
				switch(pattern->materialKey[i][j])
				{
				case 0:
					break;
				case 1:
					res*=(64-nPiecesPlaced1);
					res1*=(64-nPiecesPlaced1);
					nPiecesPlaced1+=1;
					break;
				case 2:
					res*=(64-nPiecesPlaced1)*(64-nPiecesPlaced1-1)/2;
					res1*=(64-nPiecesPlaced1)*(64-nPiecesPlaced1-1)/2;
					nPiecesPlaced1+=2;
					break;
				case 3:
					res*=(64-nPiecesPlaced1)*(64-nPiecesPlaced1-1)*(64-nPiecesPlaced1-2)/6;
					res1*=(64-nPiecesPlaced1)*(64-nPiecesPlaced1-1)*(64-nPiecesPlaced1-2)/6;
					nPiecesPlaced1+=3;
					break;
				case 4:
					res*=(64-nPiecesPlaced1)*(64-nPiecesPlaced1-1)*(64-nPiecesPlaced1-2)*(64-nPiecesPlaced1-3)/24;
					res1*=(64-nPiecesPlaced1)*(64-nPiecesPlaced1-1)*(64-nPiecesPlaced1-2)*(64-nPiecesPlaced1-3)/24;
					nPiecesPlaced1+=4;
					break;
				}
			}

		if(!pattern->symmetric)
		{
			res*=2;
			res1*=2;
		}

		pattern->nSlowIndex = res + res1;

	}
	else
	{
		uint64_t res=462; //King patterns

		uint64_t nPiecesPlaced = 2;

		for(int i=0; i<2; i++)
			for(int j=1; j<5;j++)
			{
				switch(pattern->materialKey[i][j])
				{
				case 0:
					break;
				case 1:
					res*=(64-nPiecesPlaced);
					nPiecesPlaced+=1;
					break;
				case 2:
					res*=(64-nPiecesPlaced)*(64-nPiecesPlaced-1)/2;
					nPiecesPlaced+=2;
					break;
				case 3:
					res*=(64-nPiecesPlaced)*(64-nPiecesPlaced-1)*(64-nPiecesPlaced-2)/6;
					nPiecesPlaced+=3;
					break;
				case 4:
					res*=(64-nPiecesPlaced)*(64-nPiecesPlaced-1)*(64-nPiecesPlaced-2)*(64-nPiecesPlaced-3)/24;
					nPiecesPlaced+=4;
					break;
				}
			}

		if(!pattern->symmetric)
			res*=2;

		pattern->nSlowIndex = res;
	}
}

void strToMaterialKey(char* str, char materialKey[2][5])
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

uint64_t boardToSlowIndexPawnlessGeneric(Board* b, TBPattern* pattern, int (*symmetry)(int))
{
	return 0;
}

uint64_t boardToSlowIndexPawnfulGeneric(Board* b, TBPattern* pattern, int (*symmetry)(int))
{
	return 0;
}

/*
void fillKingPatterns()
{
	int count=0;

	//King in bottom triangle

	uint64_t whiteKingSquares = FIRST_OCTANT;

	while(whiteKingSquares)
	{
		int square = pop_lsb(&whiteKingSquares);
		uint64_t blackKingSquares = ~ (squareToSquareBB(square) | kingAttacks[square]);
		while(blackKingSquares)
		{
			kingPatterns[count] = square + 64 * pop_lsb(&blackKingSquares);
			inverseKingPatterns[kingPatterns[count]] = count;
			count++;
		}
	}

	whiteKingSquares = FIRST_RAY;

	while(whiteKingSquares)
	{
		int square = pop_lsb(&whiteKingSquares);
		uint64_t blackKingSquares = UPRIGHTTRIANGLE & ~ (squareToSquareBB(square) | kingAttacks[square]);
		while(blackKingSquares)
		{
			kingPatterns[count] = square + 64 * pop_lsb(&blackKingSquares);
			inverseKingPatterns[kingPatterns[count]] = count;
			count++;
		}
	}

}
*/
