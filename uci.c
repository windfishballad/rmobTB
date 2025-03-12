/*
 * uci.c
 *
 *  Created on: Nov 17, 2024
 *      Author: david
 */


#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
 #include <sys/time.h>

#include "board.h"
#include "uci.h"
#include "movegen.h"
#include "tb.h"
#include "types.h"
#include "tbgen.h"

void uciloop()
{
	Position p;
	Move m;
	char fen[100];
	char* ptr;
	char response[8192];
	strcpy(fen, startPosFen);
	fenToPos(fen, &p);


	char str[8192];
	while(getInput(str))
	{

		if(strStartsWith(str, "quit"))
			break;



		if(strStartsWith(str, "display"))
		{
			graphicBoard(&p.board, response);
			printf("%s\n", response);
			fflush(stdout);
			*response='\0';
		}

		if(strStartsWith(str, "fen"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, "");
			fenToPos(ptr, &p);

		}


		if(strStartsWith(str, "perft "))
		{

			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			struct timeval time;
			gettimeofday(&time, NULL);
			int64_t now = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;

			uint64_t n = perft(&p.board, atoi(ptr));


			gettimeofday(&time, NULL);
			int64_t then = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;
			int64_t elapsed = then - now;
			int64_t days = elapsed / (24*60*60*1000);
			elapsed = elapsed % (24*60*60*1000);
			int64_t hours = elapsed / (60*60*1000);
			elapsed = elapsed % (60*60*1000);
			int64_t minutes = elapsed / (60*1000);
			elapsed = elapsed % (60*1000);
			int64_t seconds = elapsed / 1000;
			elapsed = elapsed % 1000;
			printf("Time taken ; %" PRId64 " days, %" PRId64 " hours, %" PRId64 " minutes, %" PRId64 " seconds, %" PRId64 " microseconds.\n", days, hours, minutes, seconds, elapsed);


			printf("%" PRIu64 "\n",n);
			fflush(stdout);

		}

		if(strStartsWith(str, "perft2"))
		{

			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			struct timeval time;
			gettimeofday(&time, NULL);
			int64_t now = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;

			uint64_t n = perft2(&p.board, atoi(ptr));


			gettimeofday(&time, NULL);
			int64_t then = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;
			int64_t elapsed = then - now;
			int64_t days = elapsed / (24*60*60*1000);
			elapsed = elapsed % (24*60*60*1000);
			int64_t hours = elapsed / (60*60*1000);
			elapsed = elapsed % (60*60*1000);
			int64_t minutes = elapsed / (60*1000);
			elapsed = elapsed % (60*1000);
			int64_t seconds = elapsed / 1000;
			elapsed = elapsed % 1000;
			printf("Time taken ; %" PRId64 " days, %" PRId64 " hours, %" PRId64 " minutes, %" PRId64 " seconds, %" PRId64 " microseconds.\n", days, hours, minutes, seconds, elapsed);


			printf("%" PRIu64 "\n",n);
			fflush(stdout);

		}


		if(strStartsWith(str, "rootPerft "))
		{

			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			//clock_t start = clock();
			printf("%" PRIu64 "\n", perftRoot(&p.board, atoi(ptr), response));
			//double time = ((double) (clock() - start)) / CLOCKS_PER_SEC;
			printf("%s\n", response);
			//printf("Time taken: %f seconds\n", time);
			fflush(stdout);

			*response = '\0';

		}

		if(strStartsWith(str, "rootPerft2"))
		{

			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			//clock_t start = clock();
			printf("%" PRIu64 "\n", perftRoot2(&p.board, atoi(ptr), response));
			//double time = ((double) (clock() - start)) / CLOCKS_PER_SEC;
			printf("%s\n", response);
			//printf("Time taken: %f seconds\n", time);
			fflush(stdout);

			*response = '\0';

		}


		if(strStartsWith(str, "printFen"))
		{

			posToFen(&p, 1, response);
			printf("%s\n", response);
			fflush(stdout);
			*response='\0';
		}
		if(strStartsWith(str, "allmoves "))
		{
			Move moves[250];
			int n = generate(&p.board, moves);
			printf("%d\n", printMoves(&p.board, moves, n, response));
			printf("%s\n", response);
			fflush(stdout);
			*response='\0';
		}
		if(strStartsWith(str, "allmoves2"))
		{
			Move moves[250];
			int n = generate2(&p.board, moves);
			printf("%d\n", printMoves(&p.board, moves, n, response));
			printf("%s\n", response);
			fflush(stdout);
			*response='\0';
		}
		if(strStartsWith(str, "move"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			while(ptr != NULL)
			{
				printf("%s\n", ptr);
				uciToMove(ptr, &p, 0, &m);
				printf("%d ; %d ; %d ; %d ; %d ; %" PRIu64 " ; %d ; %" PRIu64 "\n", m.piece, m.pieceAfter, m.castles, m.twoSquarePawnMove, m.enPassant, m.captures, m.capturedPiece, m.checkers);
				printf("%d\n", squareBBToSquare(m.to & p.board.allPieces[1-p.board.us]));
				posMakeMove(&p, &m);
				printf("%d\n", isBoardConsistent(&p.board));
				fflush(stdout);
				ptr = strtok(NULL, " ");
			}
		}
		if(strStartsWith(str, "back"))
		{
			posUndoMove(&p, &m);
			printf("%d\n", isBoardConsistent(&p.board));
			fflush(stdout);
		}
		if(strStartsWith(str, "printTBPattern1"))
		{
				ptr = strtok(str, " ");
				ptr = strtok(NULL, " ");
				int n = atoi(ptr);
				int total=0;
				uint64_t totalSize=0;
				uint64_t totalHalfSize = 0;
				uint64_t totalRamSize = 0;
				uint64_t maxRamSize = 0;
				uint64_t maxSize = 0;
				uint64_t maxHalfSize = 0;
				for(int k=2; k<=n; k++)
				{
					total+=totalPawnlessFiles[k-2];
					for(int j=0;j<totalPawnlessFiles[k-2];j++)
					{
						uint64_t size = (*(pawnlessFiles[k-2]+j))->size[0] + (*(pawnlessFiles[k-2]+j))->size[1];
						uint64_t halfSize = min((*(pawnlessFiles[k-2]+j))->size[0], (*(pawnlessFiles[k-2]+j))->size[1]);
						uint64_t ramSize = (*(pawnlessFiles[k-2]+j))->nFastIndex;
						totalSize += size;
						maxSize = max(maxSize, size);
						totalRamSize +=  ramSize;
						maxRamSize = max(ramSize, maxRamSize);
						totalHalfSize += halfSize;
						maxHalfSize = max(halfSize, maxHalfSize);
						sprintf(response, "%s", (*(pawnlessFiles[k-2]+j))->pattern);
						printf("%s : %" PRIu64 "; %" PRIu64 ", %" PRIu64 "\n", response, ramSize / 1000000, size/1000000, halfSize/1000000);
						*response = '\0';
					}
					total+=totalPawnfulFiles[k-2];
					for(int j=0;j<totalPawnfulFiles[k-2];j++)
					{
						uint64_t size = (*(pawnfulFiles[k-2]+j))->size[0] + (*(pawnfulFiles[k-2]+j))->size[1];
						uint64_t halfSize = (*(pawnfulFiles[k-2]+j))->symmetric ? size : min((*(pawnfulFiles[k-2]+j))->size[0], (*(pawnfulFiles[k-2]+j))->size[1]);
						uint64_t ramSize = (*(pawnfulFiles[k-2]+j))->nFastIndex;
						totalSize += size;
						maxSize = max(maxSize, size);
						totalRamSize +=  ramSize;
						maxRamSize = max(ramSize, maxRamSize);
						totalHalfSize += halfSize;
						maxHalfSize = max(halfSize, maxHalfSize);
						sprintf(response, "%s", (*(pawnfulFiles[k-2]+j))->pattern);
						printf("%s : %" PRIu64 "; %" PRIu64 ", %" PRIu64 "\n", response, ramSize / 1000000, size/1000000, halfSize/1000000);
						*response = '\0';
					}
				}
				printf("%d files, %" PRIu64 " ram size\n %" PRIu64 " size\n %" PRIu64 " halfsize\n %" PRIu64 " max ram size\n %" PRIu64 " max size\n %" PRIu64 " max half size\n", total, totalRamSize, totalSize, totalHalfSize, maxRamSize, maxSize, maxHalfSize);
				fflush(stdout);
		}
		if(strStartsWith(str, "printTBPattern2"))
		{
				ptr = strtok(str, " ");
				ptr = strtok(NULL, " ");
				int n = atoi(ptr);
				int total=0;
				uint64_t totalRamSize = 0, maxRamSize=0;
				for(int k=2; k<=n; k++)
				{
					total+=totalPawnless[k-2];
					for(int j=0;j<totalPawnless[k-2];j++)
					{
						uint64_t ramSize = (*(pawnless[k-2]+j))->nIndex;
						totalRamSize +=  ramSize;
						maxRamSize = max(maxRamSize, ramSize);
						printMaterialPattern(response, (*(pawnless[k-2]+j))->materialKey, (*(pawnless[k-2]+j))->sumOfRanks, (*(pawnless[k-2]+j))->sideToPlay);
						printf("%s : %" PRIu64 "\n", response, ramSize);
						*response = '\0';
					}
					total+=totalPawnful[k-2];
					for(int j=0;j<totalPawnful[k-2];j++)
					{
						uint64_t ramSize = (*(pawnfuls[k-2]+j))->nIndex;
						maxRamSize = max(maxRamSize, ramSize);
						totalRamSize +=  ramSize;
						printMaterialPattern(response, (*(pawnfuls[k-2]+j))->materialKey, (*(pawnfuls[k-2]+j))->sumOfRanks, (*(pawnfuls[k-2]+j))->sideToPlay);
						printf("%s : %" PRIu64 "\n", response, ramSize);
						*response = '\0';
					}
				}
				printf("%d files, %" PRIu64 " total ram size\n %" PRIu64 " max ram size\n", total, totalRamSize, maxRamSize);
				fflush(stdout);
		}
		if(strStartsWith(str, "setoption name Threads value "))
		{
				nThreads = min_int(atoi(str + strlen("setoption name Threads value ")), nCores);
				threads = (pthread_t*) realloc(threads, nThreads * sizeof(pthread_t));
				printf("Threads set to %d\n", nThreads);
				fflush(stdout);
		}
		if(strStartsWith(str, "countLegal1"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			int n = atoi(ptr);
			uint64_t totalIndex=0, totalLegal=0, maxIndex=0, maxLegal=0;

			struct timeval time;
			gettimeofday(&time, NULL);
			int64_t now = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;

			for(int k=2; k<=n;k++)
			{
				printf("Cardinality %d - total pawnless %d - total pawnful %d\n", k, totalPawnless[k-2], totalPawnful[k-2]);
				for(int j=0;j<totalPawnless[k-2];j++)
				{
					printf("Working on pattern : %s\n", (*(pawnless[k-2]+j))->pattern);
					printf("Number of indices in RAM: %" PRIu64 "\n", (*(pawnless[k-2]+j))->nIndex);
					totalIndex += (*(pawnless[k-2]+j))->nIndex;
					maxIndex = (*(pawnless[k-2]+j))->nIndex > maxIndex ? (*(pawnless[k-2]+j))->nIndex : maxIndex;
					countLegalPositions(*(pawnless[k-2]+j));
					printf("Number of legal positions: %" PRIu64 "\n", (*(pawnless[k-2]+j))->nLegal);
					totalLegal += (*(pawnless[k-2]+j))->nLegal;
					maxLegal =  (*(pawnless[k-2]+j))->nLegal > maxLegal ? (*(pawnless[k-2]+j))->nLegal : maxLegal;
					fflush(stdout);
				}
				for(int j=0;j<totalPawnful[k-2];j++)
				{
					printf("Working on pattern : %s\n", (*(pawnfuls[k-2]+j))->pattern);
					fflush(stdout);
					printf("Number of indices in RAM: %" PRIu64 "\n", (*(pawnfuls[k-2]+j))->nIndex);
					totalIndex += (*(pawnfuls[k-2]+j))->nIndex;
					maxIndex = (*(pawnfuls[k-2]+j))->nIndex > maxIndex ? (*(pawnfuls[k-2]+j))->nIndex : maxIndex;

					countLegalPositions(*(pawnfuls[k-2]+j));
					printf("Number of legal positions: %" PRIu64 "\n", (*(pawnfuls[k-2]+j))->nLegal);
					totalLegal += (*(pawnfuls[k-2]+j))->nLegal;
					maxLegal =  (*(pawnfuls[k-2]+j))->nLegal > maxLegal ? (*(pawnfuls[k-2]+j))->nLegal : maxLegal;
					fflush(stdout);
				}
			}

			gettimeofday(&time, NULL);
			int64_t then = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;
			int64_t elapsed = then - now;
			int64_t days = elapsed / (24*60*60*1000);
			elapsed = elapsed % (24*60*60*1000);
			int64_t hours = elapsed / (60*60*1000);
			elapsed = elapsed % (60*60*1000);
			int64_t minutes = elapsed / (60*1000);
			elapsed = elapsed % (60*1000);
			int64_t seconds = elapsed / 1000;
			elapsed = elapsed % 1000;
			printf("Time taken ; %" PRId64 " days, %" PRId64 " hours, %" PRId64 " minutes, %" PRId64 " seconds, %" PRId64 " microseconds.\n", days, hours, minutes, seconds, elapsed);
			printf("Total indices: %" PRIu64 "\n", totalIndex);
			printf("Total legal positions: %" PRIu64 "\n", totalLegal );
			printf("Max indices: %" PRIu64 "\n", maxIndex);
			printf("Max legal positions: %" PRIu64 "\n", maxLegal);
			fflush(stdout);
		}
		if(strStartsWith(str, "countLegal2"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			int n = atoi(ptr);
			uint64_t totalFastIndex=0, totalLegal=0, maxFastIndex=0, maxLegal=0, totalResetMoves=0, totalNonResetMoves=0, maxLegalMoves=0;

			struct timeval time;
			gettimeofday(&time, NULL);
			int64_t now = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;

			for(int k=2; k<=n;k++)
			{
				printf("Cardinality %d - total pawnless %d - total pawnful %d\n", k, totalPawnlessFiles[k-2], totalPawnfulFiles[k-2]);
				for(int j=0;j<totalPawnlessFiles[k-2];j++)
				{
					printf("Working on pattern : %s\n", (*(pawnlessFiles[k-2]+j))->pattern);
					printf("Number of indices in RAM: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->nFastIndex);
					totalFastIndex += (*(pawnlessFiles[k-2]+j))->nFastIndex;
					maxFastIndex = (*(pawnlessFiles[k-2]+j))->nFastIndex > maxFastIndex ? (*(pawnlessFiles[k-2]+j))->nFastIndex : maxFastIndex;
					countLegalPositions2(*(pawnlessFiles[k-2]+j));
					printf("Number of legal positions White to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->nLegal[0]);
					printf("Number of non-reset moves White to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->cumNonResets[0]);
					printf("Number of reset moves White to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->cumResets[0]);
					printf("Max legal moves White to Play: %" PRIu8 "\n", (*(pawnlessFiles[k-2]+j))->maxLegal[0]);
					printf("Number of legal positions Black to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->nLegal[1]);
					printf("Number of non-reset moves Black to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->cumNonResets[1]);
					printf("Number of reset moves Black to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->cumResets[1]);
					printf("Max legal moves Black to Play: %" PRIu8 "\n", (*(pawnlessFiles[k-2]+j))->maxLegal[1]);
					uint64_t newLegal = (*(pawnlessFiles[k-2]+j))->nLegal[0]+(*(pawnlessFiles[k-2]+j))->nLegal[1];
					totalLegal += newLegal;
					maxLegal =  newLegal > maxLegal ? newLegal : maxLegal;
					totalResetMoves += (*(pawnlessFiles[k-2]+j))->cumResets[0] + (*(pawnlessFiles[k-2]+j))->cumResets[1];
					totalNonResetMoves += (*(pawnlessFiles[k-2]+j))->cumNonResets[0] + (*(pawnlessFiles[k-2]+j))->cumNonResets[1];
					maxLegalMoves = max(maxLegalMoves, (*(pawnlessFiles[k-2]+j))->maxLegal[0]);
					maxLegalMoves = max(maxLegalMoves, (*(pawnlessFiles[k-2]+j))->maxLegal[1]);
					fflush(stdout);
				}

				for(int j=0;j<totalPawnfulFiles[k-2];j++)
				{
					printf("Working on pattern : %s\n", (*(pawnfulFiles[k-2]+j))->pattern);
					printf("Number of indices in RAM: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->nFastIndex);
					totalFastIndex += (*(pawnfulFiles[k-2]+j))->nFastIndex;
					maxFastIndex = (*(pawnfulFiles[k-2]+j))->nFastIndex > maxFastIndex ? (*(pawnfulFiles[k-2]+j))->nFastIndex : maxFastIndex;
					countLegalPositions2(*(pawnfulFiles[k-2]+j));
					printf("Number of legal positions White to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->nLegal[0]);
					printf("Number of non-reset moves White to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->cumNonResets[0]);
					printf("Number of reset moves White to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->cumResets[0]);
					printf("Max legal moves White to Play: %" PRIu8 "\n", (*(pawnfulFiles[k-2]+j))->maxLegal[0]);
					printf("Number of legal positions Black to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->nLegal[1]);
					printf("Number of non-reset moves Black to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->cumNonResets[1]);
					printf("Number of reset moves Black to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->cumResets[1]);
					printf("Max legal moves Black to Play: %" PRIu8 "\n", (*(pawnfulFiles[k-2]+j))->maxLegal[1]);
					uint64_t newLegal = (*(pawnfulFiles[k-2]+j))->nLegal[0]+(*(pawnfulFiles[k-2]+j))->nLegal[1];
					totalLegal += newLegal;
					maxLegal =  newLegal > maxLegal ? newLegal : maxLegal;
					totalResetMoves += (*(pawnfulFiles[k-2]+j))->cumResets[0] + (*(pawnfulFiles[k-2]+j))->cumResets[1];
					totalNonResetMoves += (*(pawnfulFiles[k-2]+j))->cumNonResets[0] + (*(pawnfulFiles[k-2]+j))->cumNonResets[1];
					maxLegalMoves = max(maxLegalMoves, (*(pawnfulFiles[k-2]+j))->maxLegal[0]);
					maxLegalMoves = max(maxLegalMoves, (*(pawnfulFiles[k-2]+j))->maxLegal[1]);
					fflush(stdout);
				}

			}

			gettimeofday(&time, NULL);
			int64_t then = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;
			int64_t elapsed = then - now;
			int64_t days = elapsed / (24*60*60*1000);
			elapsed = elapsed % (24*60*60*1000);
			int64_t hours = elapsed / (60*60*1000);
			elapsed = elapsed % (60*60*1000);
			int64_t minutes = elapsed / (60*1000);
			elapsed = elapsed % (60*1000);
			int64_t seconds = elapsed / 1000;
			elapsed = elapsed % 1000;
			printf("Time taken ; %" PRId64 " days, %" PRId64 " hours, %" PRId64 " minutes, %" PRId64 " seconds, %" PRId64 " microseconds.\n", days, hours, minutes, seconds, elapsed);
			printf("Total fast indices: %" PRIu64 "\n", totalFastIndex);
			printf("Total legal positions: %" PRIu64 "\n", totalLegal );
			printf("Max indices: %" PRIu64 "\n", maxFastIndex);
			printf("Max legal positions: %" PRIu64 "\n", maxLegal);
			printf("Max legal moves: %" PRIu64 "\n", maxLegalMoves);
			printf("Total resets: %" PRIu64 "\n", totalResetMoves);
			printf("Total non-resets: %" PRIu64 "\n", totalNonResetMoves);
			fflush(stdout);
		}
		if(strStartsWith(str, "countLegal3"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			int n = atoi(ptr);
			uint64_t totalFastIndex=0, totalLegal=0, maxFastIndex=0, maxLegal=0;

			struct timeval time;
			gettimeofday(&time, NULL);
			int64_t now = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;

			for(int k=2; k<=n;k++)
			{
				printf("Cardinality %d - total pawnless %d - total pawnful %d\n", k, totalPawnlessFiles[k-2], totalPawnfulFiles[k-2]);
				for(int j=0;j<totalPawnlessFiles[k-2];j++)
				{
					printf("Working on pattern : %s\n", (*(pawnlessFiles[k-2]+j))->pattern);
					printf("Number of indices in RAM: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->nFastIndex);
					totalFastIndex += (*(pawnlessFiles[k-2]+j))->nFastIndex;
					maxFastIndex = (*(pawnlessFiles[k-2]+j))->nFastIndex > maxFastIndex ? (*(pawnlessFiles[k-2]+j))->nFastIndex : maxFastIndex;
					countLegalPositions3(*(pawnlessFiles[k-2]+j));
					printf("Number of legal positions White to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->nLegal[0]);
					printf("Number of legal positions Black to Play: %" PRIu64 "\n", (*(pawnlessFiles[k-2]+j))->nLegal[1]);
					uint64_t newLegal = (*(pawnlessFiles[k-2]+j))->nLegal[0]+(*(pawnlessFiles[k-2]+j))->nLegal[1];
					totalLegal += newLegal;
					maxLegal =  newLegal > maxLegal ? newLegal : maxLegal;
					fflush(stdout);
				}
				for(int j=0;j<totalPawnfulFiles[k-2];j++)
				{
					printf("Working on pattern : %s\n", (*(pawnfulFiles[k-2]+j))->pattern);
					printf("Number of indices in RAM: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->nFastIndex);
					totalFastIndex += (*(pawnfulFiles[k-2]+j))->nFastIndex;
					maxFastIndex = (*(pawnfulFiles[k-2]+j))->nFastIndex > maxFastIndex ? (*(pawnfulFiles[k-2]+j))->nFastIndex : maxFastIndex;
					countLegalPositions3(*(pawnfulFiles[k-2]+j));
					printf("Number of legal positions White to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->nLegal[0]);
					printf("Number of legal positions Black to Play: %" PRIu64 "\n", (*(pawnfulFiles[k-2]+j))->nLegal[1]);
					uint64_t newLegal = (*(pawnfulFiles[k-2]+j))->nLegal[0]+(*(pawnfulFiles[k-2]+j))->nLegal[1];
					totalLegal += newLegal;
					maxLegal =  newLegal > maxLegal ? newLegal : maxLegal;
					fflush(stdout);
				}
			}

			gettimeofday(&time, NULL);
			int64_t then = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;
			int64_t elapsed = then - now;
			int64_t days = elapsed / (24*60*60*1000);
			elapsed = elapsed % (24*60*60*1000);
			int64_t hours = elapsed / (60*60*1000);
			elapsed = elapsed % (60*60*1000);
			int64_t minutes = elapsed / (60*1000);
			elapsed = elapsed % (60*1000);
			int64_t seconds = elapsed / 1000;
			elapsed = elapsed % 1000;
			printf("Time taken ; %" PRId64 " days, %" PRId64 " hours, %" PRId64 " minutes, %" PRId64 " seconds, %" PRId64 " microseconds.\n", days, hours, minutes, seconds, elapsed);
			printf("Total fast indices: %" PRIu64 "\n", totalFastIndex);
			printf("Total legal positions: %" PRIu64 "\n", totalLegal );
			printf("Max indices: %" PRIu64 "\n", maxFastIndex);
			printf("Max legal positions: %" PRIu64 "\n", maxLegal);
			fflush(stdout);
		}

		if(strStartsWith(str, "generate"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			int n = atoi(ptr);

			maxCardinality=n;

			printf("\n\n");

			struct timeval time;
			gettimeofday(&time, NULL);
			int64_t now = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;

			for(int k=2; k<=n;k++)
			{
				for(int j=0;j<totalPawnlessFiles[k-2];j++)
				{
					processFile(*(pawnlessFiles[k-2]+j));
					free((*(pawnlessFiles[k-2]+j))->stats[0]);
					free((*(pawnlessFiles[k-2]+j))->stats[1]);
					fflush(stdout);
				}
				for(int j=0;j<totalPawnfulFiles[k-2];j++)
				{
					processFile(*(pawnfulFiles[k-2]+j));
					free((*(pawnfulFiles[k-2]+j))->stats[0]);
					free((*(pawnfulFiles[k-2]+j))->stats[1]);
					fflush(stdout);
				}
			}

			gettimeofday(&time, NULL);
			int64_t then = ((int64_t) time.tv_sec) * 1000 + time.tv_usec / 1000;
			int64_t elapsed = then - now;
			int64_t days = elapsed / (24*60*60*1000);
			elapsed = elapsed % (24*60*60*1000);
			int64_t hours = elapsed / (60*60*1000);
			elapsed = elapsed % (60*60*1000);
			int64_t minutes = elapsed / (60*1000);
			elapsed = elapsed % (60*1000);
			int64_t seconds = elapsed / 1000;
			elapsed = elapsed % 1000;
			printf("Time taken ; %" PRId64 " days, %" PRId64 " hours, %" PRId64 " minutes, %" PRId64 " seconds, %" PRId64 " microseconds.\n", days, hours, minutes, seconds, elapsed);
			fflush(stdout);
		}

	}



}


int getInput(char *str) {

	char *ptr;

	if (fgets(str, 8192, stdin) == NULL)
		return 0;

	ptr = strchr(str, '\n');
	if (ptr != NULL) *ptr = '\0';

	ptr = strchr(str, '\r');
	if (ptr != NULL) *ptr = '\0';

	return 1;
}

