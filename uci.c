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
		if(strStartsWith(str, "checkers"))
		{
			graphicBitboard(p.board.checkers, response);
			printf("%s\n", response);
			fflush(stdout);
			*response='\0';
		}
		if(strStartsWith(str, "allPieces"))
		{
			graphicBitboard(p.board.allPieces[1] | p.board.allPieces[1], response);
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

		if(strStartsWith(str, "castlingRooks"))
		{
			graphicBitboard(p.board.castlingRooks, response);
			printf("%s\n", response);
			fflush(stdout);
			*response='\0';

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


		if(strStartsWith(str, "betweenBB"))
		{

			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			int square1 = atoi(ptr);
			ptr = strtok(NULL, " ");
			int square2 = atoi(ptr);
			graphicBitboard(betweenBB[square1][square2], response);
			printf("%s\n", response);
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
				uint64_t totalRamSize = 0;
				TBPattern patterns[10000];
				for(int k=2; k<=n; k++)
					total += enumerateTBPatterns(&patterns[total], k);
				for(int i=0;i<total;i++)
				{
					uint64_t size = patterns[i].nSlowIndex;
					uint64_t ramSize = patterns[i].nIndex;
					totalSize += size;
					totalRamSize +=  ramSize;
					printMaterialPattern(response, patterns[i].materialKey, patterns[i].sumOfRanks, patterns[i].sideToPlay);
					printf("%s : %" PRIu64 "; %" PRIu64 "\n", response, ramSize / 1000000, size/1000000);
					*response = '\0';
				}
				printf("%d files, %" PRIu64 " ram size; %" PRIu64 " size\n", total, totalRamSize/1000000, totalSize/1000000);
				fflush(stdout);

		}
		if(strStartsWith(str, "printTBPattern2"))
		{
				ptr = strtok(str, " ");
				ptr = strtok(NULL, " ");
				int n = atoi(ptr);
				int total=0;
				uint64_t totalSize=0;
				uint64_t totalRamSize = 0;
				for(int k=2; k<=n; k++)
				{
					total+=totalPawnless[k-2];
					for(int j=0;j<totalPawnless[k-2];j++)
					{
						uint64_t size = (*(pawnless[k-2]+j))->nSlowIndex;
						uint64_t ramSize = (*(pawnless[k-2]+j))->nIndex;
						totalSize += size;
						totalRamSize +=  ramSize;
						printMaterialPattern(response, (*(pawnless[k-2]+j))->materialKey, (*(pawnless[k-2]+j))->sumOfRanks, (*(pawnless[k-2]+j))->sideToPlay);
						printf("%s : %" PRIu64 "; %" PRIu64 "\n", response, ramSize / 1000000, size/1000000);
						*response = '\0';
					}
					total+=totalPawnful[k-2];
					for(int j=0;j<totalPawnful[k-2];j++)
					{
						uint64_t size = (*(pawnfuls[k-2]+j))->nSlowIndex;
						uint64_t ramSize = (*(pawnfuls[k-2]+j))->nIndex;
						totalSize += size;
						totalRamSize +=  ramSize;
						printMaterialPattern(response, (*(pawnfuls[k-2]+j))->materialKey, (*(pawnfuls[k-2]+j))->sumOfRanks, (*(pawnfuls[k-2]+j))->sideToPlay);
						printf("%s : %" PRIu64 "; %" PRIu64 "\n", response, ramSize / 1000000, size/1000000);
						*response = '\0';
					}
				}
				printf("%d files, %" PRIu64 " ram size; %" PRIu64 " size\n", total, totalRamSize/1000000, totalSize/1000000);
				fflush(stdout);
		}
		if(strStartsWith(str, "testIndex"))
		{
			graphicBoard(&p.board, response);
			printf("%s\n", response);
			int TBkey = TBKey(&p.board);
			uint64_t index = boardToIndexPawnless(&p.board, TBPatterns[TBkey], boardToIndexPawnlessGeneric);
			materialKeyIndexInverse(response, TBkey);
			printf("Pattern : %d is %s\n", TBkey, response);
			printMaterialPattern(response, TBPatterns[TBkey]->materialKey, TBPatterns[TBkey]->sumOfRanks, TBPatterns[TBkey]->sideToPlay);
			printf("Pattern : %d is %s\n", TBkey, response);
			printf("Index : %"  PRIu64 "\n\n", index);
			printf("White king index : %" PRIu64 "\n\n", index&15);
			Board newBoard;
			indexToBoardPawnless(index, &newBoard, TBPatterns[TBkey]);
			graphicBoard(&newBoard, response);
			printf("%s\n", response);

		}
		if(strStartsWith(str, "setoption name Threads value "))
		{
				nThreads = atoi(str + strlen("setoption name Threads value "));
				printf("Threads set to %d\n", nThreads);
		}
		if(strStartsWith(str, "countLegal"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			int n = atoi(ptr);
			uint64_t totalIndex=0, totalSlowIndex=0, totalLegal=0, maxIndex=0, maxSlowIndex=0, maxLegal=0;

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
					printf("Number of indices in file: %" PRIu64 "\n", (*(pawnless[k-2]+j))->nSlowIndex);
					totalSlowIndex += (*(pawnless[k-2]+j))->nSlowIndex;
					maxSlowIndex = (*(pawnless[k-2]+j))->nSlowIndex > maxSlowIndex ? (*(pawnless[k-2]+j))->nSlowIndex : maxSlowIndex;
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
					printf("Number of indices in file: %" PRIu64 "\n", (*(pawnfuls[k-2]+j))->nSlowIndex);
					totalSlowIndex += (*(pawnfuls[k-2]+j))->nSlowIndex;
					maxSlowIndex = (*(pawnfuls[k-2]+j))->nSlowIndex > maxSlowIndex ? (*(pawnfuls[k-2]+j))->nSlowIndex : maxSlowIndex;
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
			printf("Total indices: %" PRIu64 "\n", totalIndex / 1000000);
			printf("Total slow indices: %" PRIu64 "\n", totalSlowIndex / 1000000);
			printf("Total legal positions: %" PRIu64 "\n", totalLegal );
			printf("Max indices: %" PRIu64 "\n", maxIndex / 1000000);
			printf("Max slow indices: %" PRIu64 "\n", maxSlowIndex / 1000000);
			printf("Max legal positions: %" PRIu64 "\n", maxLegal / 1000000);
		}
		if(strStartsWith(str, "special"))
		{
			TBPattern pattern;
			strToMaterialKey("KPPvK", pattern.materialKey);
			completeTBPattern(&pattern);
			printf("%s\n", pattern.pattern);
			countLegalPositions(&pattern);
			printf("%" PRIu64 " legal positions\n", pattern.nLegal);
			fflush(stdout);
		}

		if(strStartsWith(str, "testRMob"))
		{
			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			rMobScore score;
			TBEntry entry;

			score.rMob = (char) atoi(ptr);
			ptr = strtok(NULL, " ");

			score.dto = (uint16_t) atoi(ptr);

			ptr = strtok(NULL, " ");
			int context = atoi(ptr);

			ptr = strtok(NULL, " ");
			int index = atoi(ptr);

			setRmob(index, context, score, &entry);

			rMobScore score2 = getRmob(index, context, &entry);

			printf("%d ; % d\n", score2.rMob, score2.dto);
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

