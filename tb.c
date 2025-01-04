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

int inverseMapping[256];

uint32_t combinatorialMappings2[2048], combinatorialMappings3[65536], combinatorialMappings4[1048576];

TBPattern TBPatterns[32768];

void initPatterns()
{
	char whiteMaterialPatterns[2000][5];
	char blackMaterialPatterns[2000][5];
	char materialPattern[2][5];
	int total=0;

	for(int cardinality =2; cardinality < 7; cardinality++)
	{
		int nPieces = cardinality -2;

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
						int key = materialKey(materialPattern);
						memcpy(&(TBPatterns[key].materialKey[0]), &materialPattern[0], 10*sizeof(char));
						completeTBPattern(&TBPatterns[key]);
						total++;
					}
				}
			}
		}
	}
	printf("Initialized %d TB material patterns.", total);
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

void initCombinatorials()
{
	int k=0;
	int l=0;
	int m=0;
	for(int i=0;i<64;i++)
		for(int j=i+1;j<64;j++)
		{
			combinatorialMappings2[k]=i+(j<<6);
			for(int n=j+1;n<64;n++)
			{
				combinatorialMappings3[l]=i+(j<<6)+(k<<12);
				for(int o=n+1; o<64; o++)
				{
					combinatorialMappings4[m]=i+(j<<6)+(k<<12)+(o<<18);
					m++;
				}
				l++;
			}
			k++;
		}
}


void materialPattern(TBPattern* res , Board* b)
{
	res->pawnful = (popcnt(b->pieces[1][0] | b->pieces[1][1]));
	res->cardinality = popcnt(b->allPieces[0] | b->allPieces[1]);
	res->blackCardinality = popcnt(b->allPieces[1]);
	res->symmetric = 1;
	for(int i=0; i<2; i++)
	{
		for(int j=4; j>=0;j--)
		{
			res->materialKey[i][j] = (char) popcnt(b->pieces[j+1][i]);
		}
	}
	printMaterialPattern(res->pattern, res->materialKey);
	for(int i=0; i<5; i++)
	{
		if(res->materialKey[0][i] != res->materialKey[1][i])
		{
			res->symmetric = 0;
			return;
		}
	}
}



void printMaterialPattern(char* res, char materialKey[2][5])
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

int materialKey(char materialKey[2][5])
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
	printMaterialPattern(res->pattern, res->materialKey);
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
		res<<=5; //white king in rightmost half
	else
		res<<=4; //white king in bottom right triangle
	res<<=6; //black king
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

uint64_t fileSize2(TBPattern* pattern)
{
	uint64_t res = pattern->symmetric ? 1 : 2; //side to move
	if(pattern->pawnful)
		res<<=5; //white king in rightmost half
	else
		res<<=4; //white king in bottom right triangle

	int nPiecesPlaced=0;


	for(int i=0; i<2; i++)
	{
			switch(pattern->materialKey[i][0])
			{
			case 0:
				break;
			case 1:
				res*=56-nPiecesPlaced;
				nPiecesPlaced+=1;
				break;
			case 2:
				res*=(56-nPiecesPlaced)*(55-nPiecesPlaced)/2;
				nPiecesPlaced+=2;
				break;
			case 3:
				res*=(56-nPiecesPlaced)*(55-nPiecesPlaced)*(54-nPiecesPlaced)/6;
				nPiecesPlaced+=3;
				break;
			case 4:
				res*=(56-nPiecesPlaced)*(55-nPiecesPlaced)*(54-nPiecesPlaced)/24;
				nPiecesPlaced+=4;
				break;
			}
	}
	nPiecesPlaced+=1;
	res *= (64-nPiecesPlaced); // (Black King)
	nPiecesPlaced+=1;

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


	return res;
}
