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
#include <time.h>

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

		if(strStartsWith(str, "perft"))
		{

			ptr = strtok(str, " ");
			ptr = strtok(NULL, " ");
			//clock_t start = clock();
			uint64_t n = perftRoot(&p.board, atoi(ptr), response);
			//printf("%" PRIu64 "\n", perftRoot(&p.board, atoi(ptr), response));
			//double time = ((double) (clock() - start)) / CLOCKS_PER_SEC;
			//printf("%s\n", response);
			printf("%" PRIu64 "\n",n);
			//printf("Time taken: %f seconds\n", time);
			fflush(stdout);

			*response = '\0';

		}
		if(strStartsWith(str, "rootPerft"))
				{

					ptr = strtok(str, " ");
					ptr = strtok(NULL, " ");
					//clock_t start = clock();
					uint64_t n = perftRoot(&p.board, atoi(ptr), response);
					printf("%" PRIu64 "\n", perftRoot(&p.board, atoi(ptr), response));
					//double time = ((double) (clock() - start)) / CLOCKS_PER_SEC;
					printf("%s\n", response);
					printf("%" PRIu64 "\n",n);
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
		if(strStartsWith(str, "allmoves"))
		{
			Move moves[250];
			int n = generate(&p.board, moves);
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
		if(strStartsWith(str, "printTBPattern"))
		{
				ptr = strtok(str, " ");
				ptr = strtok(NULL, " ");
				int n = atoi(ptr);
				int total=0;
				uint64_t totalSize=0;
				TBPattern patterns[10000];
				for(int k=2; k<=n; k++)
					total += enumerateTBPatterns(&patterns[total], k);
				for(int i=0;i<total;i++)
				{
					uint64_t size = fileSize2(patterns+i);
					uint64_t ramSize = fileSize(patterns + i);
					totalSize += size;
					printMaterialPattern(response, patterns[i].materialKey);
					printf("%s : %" PRIu64 "; %" PRIu64 "\n", response, ramSize / 1000000, size/1000000);
					*response = '\0';
				}
				printf("%d files, %" PRIu64 " size\n", total, totalSize/1000000);
				fflush(stdout);

		}
		if(strStartsWith(str, "testIndex"))
		{
			graphicBoard(&p.board, response);
			printf("%s\n", response);
			int TBkey = TBKey(&p.board);
			uint64_t index = boardToIndexPawnless(&p.board, &TBPatterns[TBkey]);
			materialKeyIndexInverse(response, TBkey);
			printf("Pattern : %d is %s\n", TBkey, response);
			printMaterialPattern(response, TBPatterns[TBkey].materialKey);
			printf("Pattern : %d is %s\n", TBkey, response);
			printf("Index : %"  PRIu64 "\n\n", index);
			printf("White king index : %" PRIu64 "\n\n", index&15);
			Board newBoard;
			indexToBoardPawnless(index, &newBoard, &TBPatterns[TBkey]);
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
			for(int k=2; k<=n;k++)
			{
				for(int j=0;j<totalPawnless[k];k++)
				{
					printf("Working on pattern : %s\n", (*(pawnless[k]+j))->pattern);
					printf("Number of indices in RAM: %" PRIu64 "\n", fileSize(*(pawnless[k]+j)));
					printf("Number of indices in file: %" PRIu64 "\n", fileSize2(*(pawnless[k]+j)));
				}
			}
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

