/*
 * main.c
 *
 *  Created on: Nov 9, 2024
 *      Author: windfishballad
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

#include "types.h"
#include "board.h"
#include "uci.h"
#include "tb.h"
#include "tbgen.h"

int main(int argc, char** argv) {

	//Prepare threads and affinity
	memset(activeNumaNodes, 0, 32 * sizeof(int));
	nThreads = GetCPUCount();
	nCores=nThreads;
	printf("%d CPU detected, setting threads to max by default\n", nThreads);
	threads = (pthread_t*) malloc(nThreads * sizeof(pthread_t));


	pthread_t me = pthread_self();
	cpu_set_t cpuset;

	CPU_ZERO(&cpuset);
	CPU_SET(cores[0], &cpuset);
	pthread_setaffinity_np(me, sizeof(cpu_set_t), &cpuset);

	thisNode = numaNodes[0];
	thisCore = cores[0];

	tbgenData = (TBGenData**) malloc(32 * sizeof(TBGenData*));
	movegenData = (MovegenData**) malloc(32 * sizeof(MovegenData*));

	tbgenData[thisNode] = (TBGenData*) numa_alloc_local(sizeof(TBGenData));
	movegenData[thisNode] = (MovegenData*) numa_alloc_local(sizeof(MovegenData));



	printf("Reset mobility tablebase generator by windfishballad\n");

	fflush(stdout);

	initAttacks();



	initZobrist();
	initRegions();
	initInverseMapping();
	fillKingPatterns();
	initCombinatorials();

	fillPawnPatterns();

	for(int i=0; i<32; i++)
	{
		if(activeNumaNodes[i] && (i!= thisNode))
		{
			movegenData[i] = (MovegenData*) numa_alloc_onnode(sizeof(MovegenData), i);
			memcpy(movegenData[i],movegenData[thisNode],sizeof(MovegenData));
			tbgenData[i] = (TBGenData*) numa_alloc_onnode(sizeof(TBGenData), i);
			memcpy(tbgenData[i],tbgenData[thisNode],sizeof(TBGenData));
		}
	}


	initPatterns();


	for(int i=0; i<32; i++)
	{
		if(activeNumaNodes[i])
		{
			for(int k=2; k <=6; k++)
			{
				for(int j=0; j<totalPawnlessFiles[k-2]; j++)
				{
					if(i == thisNode)
					{
						(*(pawnlessFiles[k-2]+j))->copies[i] = *(pawnlessFiles[k-2]+j);
					}
					else
					{
						(*(pawnlessFiles[k-2]+j))->copies[i] = (TBFile*) numa_alloc_onnode(sizeof(TBFile), i);
						memcpy((*(pawnlessFiles[k-2]+j))->copies[i], *(pawnlessFiles[k-2]+j),sizeof(TBFile));
						int saveNode = thisNode;
						thisNode = i;
						completeTBFile((*(pawnlessFiles[k-2]+j))->copies[i]);
						thisNode = saveNode;
					}
				}
				for(int j=0; j<totalPawnfulFiles[k-2]; j++)
				{
					if(i == thisNode)
					{
						(*(pawnfulFiles[k-2]+j))->copies[i] = *(pawnfulFiles[k-2]+j);
					}
					else
					{
						(*(pawnfulFiles[k-2]+j))->copies[i] = (TBFile*) numa_alloc_onnode(sizeof(TBFile), i);
						memcpy((*(pawnfulFiles[k-2]+j))->copies[i], *(pawnfulFiles[k-2]+j),sizeof(TBFile));
						int saveNode = thisNode;
						thisNode = i;
						completeTBFile((*(pawnfulFiles[k-2]+j))->copies[i]);
						thisNode = saveNode;
					}
				}
				for(int j=0; j<totalPawnless[k-2]; j++)
				{
					if(i == thisNode)
					{
						(*(pawnless[k-2]+j))->copies[i] = *(pawnless[k-2]+j);
						if((*(pawnless[k-2]+j))->symmetric)
						{
							int symmetricKey = materialKeyIndex((*(pawnless[k-2]+j))->materialKey, (*(pawnless[k-2]+j))->sumOfRanks, (*(pawnless[k-2]+j))->sideToPlay) + 32;
							TBPatterns[symmetricKey]->copies[i] = TBPatterns[symmetricKey];
						}
					}
					else
					{
						(*(pawnless[k-2]+j))->copies[i] = (TBPattern*) numa_alloc_onnode(sizeof(TBPattern), i);
						memcpy((*(pawnless[k-2]+j))->copies[i], *(pawnless[k-2]+j),sizeof(TBPattern));
						int saveNode = thisNode;
						thisNode = i;
						completeTBPattern((*(pawnless[k-2]+j))->copies[i]);
						if((*(pawnless[k-2]+j))->symmetric)
						{
							int symmetricKey = materialKeyIndex((*(pawnless[k-2]+j))->materialKey, (*(pawnless[k-2]+j))->sumOfRanks, (*(pawnless[k-2]+j))->sideToPlay) + 32;
							TBPatterns[symmetricKey]->copies[i] = (TBPattern*) numa_alloc_onnode(sizeof(TBPattern), i);
							memcpy(TBPatterns[symmetricKey]->copies[i], TBPatterns[symmetricKey],sizeof(TBPattern));
							completeTBPattern(TBPatterns[symmetricKey]->copies[i]);
						}
						thisNode = saveNode;
					}
				}
				for(int j=0; j<totalPawnful[k-2]; j++)
				{
					if(i == thisNode)
					{
						(*(pawnfuls[k-2]+j))->copies[i] = *(pawnfuls[k-2]+j);
						if((*(pawnfuls[k-2]+j))->symmetric)
						{
							int symmetricKey = materialKeyIndex((*(pawnfuls[k-2]+j))->materialKey, (*(pawnfuls[k-2]+j))->sumOfRanks, (*(pawnfuls[k-2]+j))->sideToPlay) + 32;
							TBPatterns[symmetricKey]->copies[i] = TBPatterns[symmetricKey];
						}
					}
					else
					{
						(*(pawnfuls[k-2]+j))->copies[i] = (TBPattern*) numa_alloc_onnode(sizeof(TBPattern), i);
						memcpy((*(pawnfuls[k-2]+j))->copies[i], *(pawnfuls[k-2]+j),sizeof(TBPattern));
						int saveNode = thisNode;
						thisNode = i;
						completeTBPattern((*(pawnfuls[k-2]+j))->copies[i]);
						if((*(pawnfuls[k-2]+j))->symmetric)
						{
							int symmetricKey = materialKeyIndex((*(pawnfuls[k-2]+j))->materialKey, (*(pawnfuls[k-2]+j))->sumOfRanks, (*(pawnfuls[k-2]+j))->sideToPlay) + 32;
							TBPatterns[symmetricKey]->copies[i] = (TBPattern*) numa_alloc_onnode(sizeof(TBPattern), i);
							memcpy(TBPatterns[symmetricKey]->copies[i], TBPatterns[symmetricKey],sizeof(TBPattern));
							completeTBPattern(TBPatterns[symmetricKey]->copies[i]);
						}
						thisNode = saveNode;
					}
				}
			}
		}
	}


	prepareFolders();

	printf("Initialization complete\n");

	fflush(stdout);




	uciloop();






	return 0;
}
