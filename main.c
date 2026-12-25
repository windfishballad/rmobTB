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

static void usage(const char* name)
{
	printf("Usage: %s [options]\n\n"
			"Folders of the tables:\n"
			"  --rmob FOLDER        scores (default: %s)\n"
			"  --dto FOLDER         distances (default: %s)\n"
			"  --xtra FOLDER        extra data (default: %s)\n\n"
			"Temporary folders, which should be on fast disks:\n"
			"  --temp FOLDER        the three of them\n"
			"  --temp-rmob FOLDER   uncompressed scores (default: %s)\n"
			"  --temp-dto FOLDER    uncompressed distances (default: %s)\n"
			"  --temp-xtra FOLDER   uncompressed extra data, and the logs written while solving (default: %s)\n\n"
			"Then type: generate N, resume N, or quit\n", name, rmobPath, dtoPath, xtraPath, tempRmobPath, tempDtoPath, tempXtraPath);
}

//Returns 0 if the options are not valid. If a folder is given several times, the last one is used

static int readOptions(int argc, char** argv)
{
	const struct {const char* name; char* paths[3];} options[7] = {{"--rmob", {rmobPath}}, {"--dto", {dtoPath}}, {"--xtra", {xtraPath}},
			{"--temp", {tempRmobPath, tempDtoPath, tempXtraPath}}, {"--temp-rmob", {tempRmobPath}}, {"--temp-dto", {tempDtoPath}}, {"--temp-xtra", {tempXtraPath}}};

	for(int i=1; i<argc; i+=2)
	{
		int found = 0;
		while((found < 7) && strcmp(argv[i], options[found].name))
			found++;

		if(found == 7)
		{
			fprintf(stderr, "Unknown option: %s\n", argv[i]);
			return 0;
		}
		if((i + 1 == argc) || !argv[i+1][0] || !strncmp(argv[i+1], "--", 2))
		{
			fprintf(stderr, "%s needs a folder\n", argv[i]);
			return 0;
		}
		if(strlen(argv[i+1]) >= sizeof(rmobPath))
		{
			fprintf(stderr, "The folder given with %s is too long\n", argv[i]);
			return 0;
		}

		for(int j=0; (j < 3) && options[found].paths[j]; j++)
			strcpy(options[found].paths[j], argv[i+1]);
	}

	return 1;
}

int main(int argc, char** argv) {

	if((argc == 2) && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")))
	{
		usage(argv[0]);
		return 0;
	}

	if(!readOptions(argc, argv))
	{
		fprintf(stderr, "See %s --help\n", argv[0]);
		return 1;
	}

	if(!prepareFolders())
		return 1;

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


	printf("Initialization complete\n");

	fflush(stdout);




	uciloop();






	return 0;
}
