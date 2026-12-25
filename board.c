/*
 * board.c
 *
 *  Created on: Nov 9, 2024
 *      Author: windfishballad
 */

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "board.h"

#include "types.h"

#include "movegen.h"

const uint64_t RANK_BB[8] = {0xFF, 0xFF00, 0xFF0000, 0xFF000000, 0xFF00000000, 0xFF0000000000, 0xFF000000000000,
		0xFF00000000000000};
const uint64_t FILE_BB[8] = {0x0101010101010101, 0x0202020202020202, 0x0404040404040404, 0x0808080808080808,
		0x1010101010101010, 0x2020202020202020, 0x4040404040404040, 0x8080808080808080};

const char SquareToUci[64][2] = {"a1","b1","c1","d1","e1","f1","g1","h1", "a2", "b2", "c2", "d2", "e2", "f2", "g2", "h2",
		"a3", "b3", "c3", "d3", "e3", "f3", "g3", "h3", "a4", "b4", "c4", "d4", "e4", "f4", "g4", "h4", "a5", "b5", "c5", "d5",
		"e5", "f5", "g5", "h5", "a6", "b6", "c6", "d6", "e6", "f6", "g6", "h6", "a7", "b7", "c7", "d7", "e7", "f7", "g7", "h7",
		"a8", "b8", "c8", "d8", "e8", "f8", "g8", "h8"};

const char FileToUci[16] = "ABCDEFGHabcdefgh";

const char Pieces[12] = "KPNBRQkpnbrq";

const char startPosFen[] = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1 -g20.5";

MovegenData** movegenData;

uint64_t pieceZobrist[6][2][64];
uint64_t epZobrist[65];
uint64_t castlingZobrist[65];

int destination(int square, int offset[2]) {

	int targetRank = rankFromSquare(square) + offset[1];
	int targetFile = fileFromSquare(square) + offset[0];

	if( (0 <= targetFile) && (targetFile <= 7) && (0 <= targetRank) && (targetRank <= 7) )
			return targetFile + (targetRank << 3);

	return 64;

}

uint64_t diagonalAttacks(int square, uint64_t occupancy){

	uint64_t res = 0;

	int diagonalDirections[4][2] = { {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};


	for(int i=0; i<4; i++) {
		int currentSquare = square;
		int targetSquare;
		while(targetSquare = destination(currentSquare, diagonalDirections[i]), targetSquare != 64)
		{
			uint64_t newSquareBB = squareToSquareBB(targetSquare);
			res |= newSquareBB;
			if(newSquareBB & occupancy) break;
			currentSquare = targetSquare;

		}
	}

	return res;
}

uint64_t straightAttacks(int square, uint64_t occupancy){

	uint64_t res = 0;

	int straightDirections[4][2] = { {-1, 0}, {0, -1}, {1, 0}, {0, 1}};


	for(int i=0; i<4; i++) {
		int currentSquare = square;
		int targetSquare;
		while(targetSquare = destination(currentSquare, straightDirections[i]), targetSquare != 64)
		{
			uint64_t newSquareBB = squareToSquareBB(targetSquare);
			res |= newSquareBB;
			if(newSquareBB & occupancy) break;
			currentSquare = targetSquare;

		}
	}

	return res;
}

void initAttacks() {


	int offsetUpLeft[2] = {-1, 1};
	int offsetUpRight[2] = {1, 1};
	int offsetDownLeft[2] = {-1, -1};
	int offsetDownRight[2] = {1, -1};


	for(int square=0; square<64; square++) {
		movegenData[thisNode]->pawnAttacks[square][0]=0;
		movegenData[thisNode]->pawnAttacks[square][0] |= destination(square, offsetUpLeft) != 64 ? squareToSquareBB(destination(square, offsetUpLeft)) : 0;
		movegenData[thisNode]->pawnAttacks[square][0] |= destination(square, offsetUpRight) != 64 ? squareToSquareBB(destination(square, offsetUpRight)) : 0;
		movegenData[thisNode]->pawnAttacks[square][1] |= destination(square, offsetDownLeft) != 64 ? squareToSquareBB(destination(square, offsetDownLeft)) : 0;
		movegenData[thisNode]->pawnAttacks[square][1] |= destination(square, offsetDownRight) != 64 ? squareToSquareBB(destination(square, offsetDownRight)) : 0;
	}

	int knightOffsets[8][2] = { {-2, -1}, {-2, 1}, {-1, -2}, {-1, 2}, {1, -2}, {1, 2}, {2, -1}, {2, 1}};

	for(int square=0; square<64; square++) {
		movegenData[thisNode]->knightAttacks[square] = 0;
		for(int j=0; j<8; j++)
			movegenData[thisNode]->knightAttacks[square] |= destination(square, knightOffsets[j]) != 64 ? squareToSquareBB(destination(square, knightOffsets[j])) : 0;
	}

	int kingOffsets[8][2] = { {-1,-1}, {-1,0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}};

	for(int square=0; square<64; square++) {
		movegenData[thisNode]->kingAttacks[square] = 0;
		for(int j=0; j<8; j++)
			movegenData[thisNode]->kingAttacks[square] |=  destination(square, kingOffsets[j]) != 64 ? squareToSquareBB(destination(square, kingOffsets[j])) : 0;
	}



	for(int square=0; square<64; square++)
	{
		uint64_t occupancy = 0;
		uint64_t edge = ((FILE_BB[0] | FILE_BB[7]) & ~FILE_BB[fileFromSquare(square)])
				| ((RANK_BB[0] | RANK_BB[7]) & ~ RANK_BB[rankFromSquare(square)]);

		movegenData[thisNode]->bishopMasks[square] = diagonalAttacks(square, 0) & ~ edge;

		do
		{
			movegenData[thisNode]->bishopAttacks[square][pext(occupancy, movegenData[thisNode]->bishopMasks[square])] = diagonalAttacks(square, occupancy);
			occupancy= (occupancy - movegenData[thisNode]->bishopMasks[square]) & movegenData[thisNode]->bishopMasks[square];
		}
		while(occupancy);

		occupancy = 0;
		movegenData[thisNode]->rookMasks[square] = straightAttacks(square, 0) & ~ edge;

		do
		{
			movegenData[thisNode]->rookAttacks[square][pext(occupancy, movegenData[thisNode]->rookMasks[square])] = straightAttacks(square, occupancy);
			occupancy= (occupancy - movegenData[thisNode]->rookMasks[square]) & movegenData[thisNode]->rookMasks[square];
		}
		while(occupancy);
	}

	for(int square=0; square<63; square++)
	{
		for(int square2=square+1; square2<64; square2++)
		{
			movegenData[thisNode]->betweenBB[square][square2] = 0;
			if(movegenData[thisNode]->bishopAttacks[square][0] & squareToSquareBB(square2))
			{
				if(!((square2 -square)  % 7) & (square != 0 || square2 != 63))
					for(int i=0;i<=(square2 - square) / 7; i++)
						movegenData[thisNode]->betweenBB[square][square2] |= squareToSquareBB(square + 7*i);
				if(!((square2 -square)  % 9))
					for(int i=0;i<=(square2 - square) / 9; i++)
						movegenData[thisNode]->betweenBB[square][square2] |= squareToSquareBB(square + 9*i);
			}
			if(movegenData[thisNode]->rookAttacks[square][0] & squareToSquareBB(square2))
			{
				if(!((square2 -square)  % 8))
					for(int i=0;i<=(square2 - square) / 8; i++)
						movegenData[thisNode]->betweenBB[square][square2] |= squareToSquareBB(square + 8*i);
				else
					for(int i=0;i<=(square2 - square); i++)
						movegenData[thisNode]->betweenBB[square][square2] |= squareToSquareBB(square + i);
			}
			movegenData[thisNode]->betweenBB[square2][square] = movegenData[thisNode]->betweenBB[square][square2];
		}
	}
	for(int i=0; i<65; i++)
	{
		movegenData[thisNode]->betweenBB[i][64] = ~ 0;
		movegenData[thisNode]->betweenBB[64][i] = ~ 0;
	}
	for(int i=0; i<64; i++)
	{
		movegenData[thisNode]->betweenBB[i][i] = squareToSquareBB(i);
	}
}

int makeMove(Board *b, Move *m, MovegenData* data)
{
	m->epSquareBefore = b->epSquare;
	m->castlingRooksBefore = b->castlingRooks;
	m->checkersBefore = b->checkers;

	b->epSquare=0;
	if(!m->castles)
	{
		b->pieces[m->piece][b->us] ^= m->from;
		b->pieces[m->pieceAfter][b->us] |= m->to;
		b->allPieces[b->us] ^= ( m->from | m->to);

		if(m->captures)
		{
			b->pieces[m->capturedPiece][1-b->us] ^=  m->to;
			b->allPieces[1-b->us] ^= m->to;
			b->castlingRooks &= ~ m->to;
		}

		if(m->enPassant)
		{
			uint64_t capturedPawn = ~ (b->us ? m->to << 8 : m->to >> 8);
			b->pieces[1][1-b->us] &= capturedPawn;
			b->allPieces[1-b->us] &= capturedPawn;
			b->checkers = checkers(b, 1-b->us, data);

		}
		else
			b->checkers = m->checkers;

		if(!m->safe && checkers(b, b->us, data))
		{
			b->us = 1 - b->us;
			undoMove(b, m);
			return 0;
		}

		b->castlingRooks &= ~ m->from;

		if(!m->piece)
			b->castlingRooks &= (b->us ? ~ RANK_BB[7] : ~ RANK_BB[0]);

		if((m->twoSquarePawnMove) &&
				(m->to & (((b->pieces[1][1-b->us] & ~ FILE_BB[7])<< 1) | ((b->pieces[1][1-b->us] & ~ FILE_BB[0]) >> 1))))
			b->epSquare = b->us ? m->to << 8 : m->to >> 8;
	}
	else
	{

		b->pieces[4][b->us] ^= m->to;
		b->pieces[0][b->us] = (m->castles == 1) ? (b->us ? squareToSquareBB(58) : squareToSquareBB(2)) : (b->us ? squareToSquareBB(62) : squareToSquareBB(6));
		b->pieces[4][b->us] |= (m->castles == 1) ? (b->us ? squareToSquareBB(59) : squareToSquareBB(3)) : (b->us ? squareToSquareBB(61) : squareToSquareBB(5));
		b->allPieces[b->us] ^= (m->to | m->from);
		b->allPieces[b->us] |= b->pieces[0][b->us] | b->pieces[4][b->us];
		b->castlingRooks &= (b->us ? ~ RANK_BB[7] : ~ RANK_BB[0]);


		if(attacked(b, data->betweenBB[squareBBToSquare(m->from)][squareBBToSquare(b->pieces[0][b->us])], b->us, data))
		{
			b->us = 1 - b->us;
			undoMove(b,m);
			return 0;
		}
		else
		{
			b->checkers = checkers(b, 1-b->us, data);
		}
	}

	b->us = 1 - b->us;


	return 1;

}

void undoMove(Board *b, Move *m)
{
	b->us = 1 - b->us;

	if(!m->castles)
	{
		b->pieces[m->piece][b->us] |= m->from;
		b->pieces[m->pieceAfter][b->us] ^= m->to;
		b->allPieces[b->us] |= m->from;
		b->allPieces[b->us] ^= m->to;
		if(m->captures)
		{
			b->pieces[m->capturedPiece][1-b->us] |= m->to;
			b->allPieces[1-b->us] |= m->to;
		}
		if(m->enPassant)
		{
			b->pieces[1][1-b->us] |= b->us ? m->to  << 8 : m->to >> 8;
			b->allPieces[1-b->us] |= b->pieces[1][1-b->us];
		}
	}
	else
	{
		uint64_t castledRook = (m->castles == 1) ? (b->us ? squareToSquareBB(59) : squareToSquareBB(3)) : (b->us ? squareToSquareBB(61) : squareToSquareBB(5));
		b->allPieces[b->us] ^= (b->pieces[0][b->us] | castledRook);
		b->pieces[0][b->us] = m->from;
		b->pieces[4][b->us] ^= castledRook;
		b->pieces[4][b->us] |= m->to;
		b->allPieces[b->us] |= b->pieces[0][b->us] | b->pieces[4][b->us];
	}

	b->epSquare = m->epSquareBefore;
	b->castlingRooks = m->castlingRooksBefore;
	b->checkers = m->checkersBefore;
}

int posMakeMove(Position *p, Move *m, MovegenData* data)
{
	m->resetCountBefore = p->resetCount;
	m->rMobAccrualBefore = p->rMobAccrual;

	if(makeMove(&p->board, m, data))
	{
		p->plyCount++;
		if((m->piece== 1) || (m->captures))
			p->resetCount=0;
		else
			p->resetCount++;
		return 1;
	}
	return 0;
}


void posUndoMove(Position *p, Move *m)
{
	undoMove(&p->board, m);
	p->plyCount--;
	p->resetCount = m->resetCountBefore;
	p->rMobAccrual = m->rMobAccrualBefore;
}

void graphicBoard(Board* b, char* res) {
	strcpy(res, "x x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\n\n");

	for(int i=0;i<64;i++) {
		uint64_t squareBB = squareToSquareBB(i);
		if(squareBB & b->epSquare)
			res[(7 - rankFromSquare(i))*16 + fileFromSquare(i)*2]='y';

		for(int j=0;j<6;j++)
			for(int k=0;k<2;k++)
				if(squareBB & b->pieces[j][k])
					res[(7 - rankFromSquare(i))*16 + fileFromSquare(i)*2] = Pieces[j+6*k];
	}
}


void posToFen(Position* p, int isFRC, char* res) {


	int currentPlace=0;


	for(int i=7; i>-1; i--) {
		int emptyCounter=0;
		for(int j=0; j<8; j++)
		{
			int loop = 1;
			for(int k=0; (k<6) && loop; k++)
				for(int l=0;(l<2) && loop;l++)
				{
					if(squareToSquareBB(8*i +j) & p->board.pieces[k][l]) {
						if(emptyCounter) {
							res[currentPlace] = emptyCounter+'0';
							emptyCounter = 0;
							currentPlace++;
						}
						res[currentPlace] = Pieces[6*l+k];
						currentPlace++;
						loop = 0;
					}
				}
			emptyCounter += loop;
		}


		if(emptyCounter)
		{
			res[currentPlace]=emptyCounter+'0';
			currentPlace++;
		}
		if(i>0)
			res[currentPlace]='/';
		else
			res[currentPlace]=' ';

		currentPlace++;

	}



	res[currentPlace] = p->board.us ? 'b' : 'w';
	currentPlace++;
	res[currentPlace] = ' ';
	currentPlace++;

	if(p->board.castlingRooks)
	{
		if(isFRC)
		{
			uint64_t b = p->board.castlingRooks;
			while(b)
			{
				int castlingRook = pop_lsb(&b);
				int owner = (castlingRook < 8) ? 0 : 1;
				res[currentPlace] = FileToUci[8*owner + fileFromSquare(castlingRook)];
				currentPlace++;
			}
		}
		else
		{
			int rookSquares[4] = {7, 0, 63, 56};
			char castlingRight[4] = "KQkq";
			for(int i=0;i<4;i++)
				if(p->board.castlingRooks & squareToSquareBB(rookSquares[i]))
				{
					res[currentPlace]=castlingRight[i];
					currentPlace++;
				}
		}
	}
	else
	{
		res[currentPlace] = '-';
		currentPlace++;
	}

	res[currentPlace] = ' ';
	currentPlace++;

	if(p->board.epSquare)
	{
		res[currentPlace]= SquareToUci[squareBBToSquare(p->board.epSquare)][0];
		currentPlace++;
		res[currentPlace]= SquareToUci[squareBBToSquare(p->board.epSquare)][1];
		currentPlace++;
	}
	else
	{
		res[currentPlace] = '-';
		currentPlace++;
	}

	res[currentPlace] = ' ';
	currentPlace++;

	res[currentPlace] = p->resetCount;
	currentPlace += sprintf(&res[currentPlace], "%d", p->resetCount);
	res[currentPlace] =' ';
	currentPlace++;
	currentPlace += sprintf(&res[currentPlace], "%d", 1 + p->plyCount/2);
	res[currentPlace] = ' ';
	currentPlace++;

	char rMob[8];
	writeRMob(p->rMobAccrual, rMob);
	sprintf(&res[currentPlace], "%s", rMob);


}

void boardToFen(Board* b, int isFRC, char* res)
{


	int currentPlace=0;


	for(int i=7; i>-1; i--) {
		int emptyCounter=0;
		for(int j=0; j<8; j++)
		{
			int loop = 1;
			for(int k=0; (k<6) && loop; k++)
				for(int l=0;(l<2) && loop;l++)
				{
					if(squareToSquareBB(8*i +j) & b->pieces[k][l]) {
						if(emptyCounter) {
							res[currentPlace] = emptyCounter+'0';
							emptyCounter = 0;
							currentPlace++;
						}
						res[currentPlace] = Pieces[6*l+k];
						currentPlace++;
						loop = 0;
					}
				}
			emptyCounter += loop;
		}


		if(emptyCounter)
		{
			res[currentPlace]=emptyCounter+'0';
			currentPlace++;
		}
		if(i>0)
			res[currentPlace]='/';
		else
			res[currentPlace]=' ';

		currentPlace++;

	}



	res[currentPlace] = b->us ? 'b' : 'w';
	currentPlace++;
	res[currentPlace] = ' ';
	currentPlace++;

	if(b->castlingRooks)
	{
		if(isFRC)
		{
			uint64_t c = b->castlingRooks;
			while(b)
			{
				int castlingRook = pop_lsb(&c);
				int owner = (castlingRook < 8) ? 0 : 1;
				res[currentPlace] = FileToUci[8*owner + fileFromSquare(castlingRook)];
				currentPlace++;
			}
		}
		else
		{
			int rookSquares[4] = {7, 0, 63, 56};
			char castlingRight[4] = "KQkq";
			for(int i=0;i<4;i++)
				if(b->castlingRooks & squareToSquareBB(rookSquares[i]))
				{
					res[currentPlace]=castlingRight[i];
					currentPlace++;
				}
		}
	}
	else
	{
		res[currentPlace] = '-';
		currentPlace++;
	}

	res[currentPlace] = ' ';
	currentPlace++;

	if(b->epSquare)
	{
		res[currentPlace]= SquareToUci[squareBBToSquare(b->epSquare)][0];
		currentPlace++;
		res[currentPlace]= SquareToUci[squareBBToSquare(b->epSquare)][1];
		currentPlace++;
	}
	else
	{
		res[currentPlace] = '-';
		currentPlace++;
	}

	res[currentPlace] = '\0';

}

void fenToPos(char* fen, Position* p, MovegenData* data)
{

	for(int i=0;i<6;i++)
		for(int j=0;j<2;j++)
			p->board.pieces[i][j]=0;


	p->board.allPieces[0]=0;
	p->board.allPieces[1]=0;

	p->board.epSquare=0;
	p->board.castlingRooks=0;

	p->board.us=0;

	char* position = strtok(fen, " ");

	int currentRank=7;
	int currentFile=0;

	while(*position != '\0')
	{
		if(isdigit(*position))
			currentFile += *position - '0';
		else
		{
			uint64_t newPiece;
			switch(*position)
			{
			case '/':
				currentRank--;
				currentFile=0;
				break;
			case 'K':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[0][0] |= newPiece;
				p->board.allPieces[0] |= newPiece;
				currentFile++;
				break;
			case 'P':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[1][0] |= newPiece;
				p->board.allPieces[0] |= newPiece;
				currentFile++;
				break;
			case 'N':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[2][0] |= newPiece;
				p->board.allPieces[0] |= newPiece;
				currentFile++;
				break;
			case 'B':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[3][0] |= newPiece;
				p->board.allPieces[0] |= newPiece;
				currentFile++;
				break;
			case 'R':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[4][0] |= newPiece;
				p->board.allPieces[0] |= newPiece;
				currentFile++;
				break;
			case 'Q':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[5][0] |= newPiece;
				p->board.allPieces[0] |= newPiece;
				currentFile++;
				break;
				break;
			case 'k':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[0][1] |= newPiece;
				p->board.allPieces[1] |= newPiece;
				currentFile++;
				break;
			case 'p':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[1][1] |= newPiece;
				p->board.allPieces[1] |= newPiece;
				currentFile++;
				break;
			case 'n':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[2][1] |= newPiece;
				p->board.allPieces[1] |= newPiece;
				currentFile++;
				break;
			case 'b':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[3][1] |= newPiece;
				p->board.allPieces[1] |= newPiece;
				currentFile++;
				break;
			case 'r':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[4][1] |= newPiece;
				p->board.allPieces[1] |= newPiece;
				currentFile++;
				break;
			case 'q':
				newPiece = squareToSquareBB(8*currentRank + currentFile);
				p->board.pieces[5][1] |= newPiece;
				p->board.allPieces[1] |= newPiece;
				currentFile++;
				break;
			}
		}
		position++;
	}



	char* side = strtok(NULL, " ");

	if(side != NULL)
		p->board.us = (*side == 'w') ? 0 : 1;

	char* castling = strtok(NULL, " ");

	if(castling != NULL)
	{
		int nTokens = strlen(castling);

		for(int i=0; i < nTokens; i++)
		{
			int kingSquare;
			switch(castling[i])
			{
			case 'A':
				p->board.castlingRooks |= squareToSquareBB(0);
				break;
			case 'B':
				p->board.castlingRooks |= squareToSquareBB(1);
				break;
			case 'C':
				p->board.castlingRooks |= squareToSquareBB(2);
				break;
			case 'D':
				p->board.castlingRooks |= squareToSquareBB(3);
				break;
			case 'E':
				p->board.castlingRooks |= squareToSquareBB(4);
				break;
			case 'F':
				p->board.castlingRooks |= squareToSquareBB(5);
				break;
			case 'G':
				p->board.castlingRooks |= squareToSquareBB(6);
				break;
			case 'H':
				p->board.castlingRooks |= squareToSquareBB(7);
				break;
			case 'a':
				p->board.castlingRooks |= squareToSquareBB(56);
				break;
			case 'b':
				p->board.castlingRooks |= squareToSquareBB(57);
				break;
			case 'c':
				p->board.castlingRooks |= squareToSquareBB(58);
				break;
			case 'd':
				p->board.castlingRooks |= squareToSquareBB(59);
				break;
			case 'e':
				p->board.castlingRooks |= squareToSquareBB(60);
				break;
			case 'f':
				p->board.castlingRooks |= squareToSquareBB(61);
				break;
			case 'g':
				p->board.castlingRooks |= squareToSquareBB(62);
				break;
			case 'h':
				p->board.castlingRooks |= squareToSquareBB(63);
				break;
			case 'K':
				kingSquare =  ctz(p->board.pieces[0][0]);
				for(int j=kingSquare+1; j<8; j++)
					if(p->board.pieces[4][0] & squareToSquareBB(j))
					{
						p->board.castlingRooks |= squareToSquareBB(j);
						break;
					}
				break;
			case 'Q':
				kingSquare =  ctz(p->board.pieces[0][0]);
				for(int j=kingSquare-1; j>-1; j--)
					if(p->board.pieces[4][0] & squareToSquareBB(j))
					{
						p->board.castlingRooks |= squareToSquareBB(j);
						break;
					}
				break;
			case 'k':
				kingSquare =  ctz(p->board.pieces[0][1]);
				for(int j=kingSquare+1; j<64; j++)
					if(p->board.pieces[4][1] & squareToSquareBB(j))
					{
						p->board.castlingRooks |= squareToSquareBB(j);
						break;
					}
				break;
			case 'q':
				kingSquare =  ctz(p->board.pieces[0][1]);
				for(int j=kingSquare-1; j>55; j--)
					if(p->board.pieces[4][1] & squareToSquareBB(j))
					{
						p->board.castlingRooks |= squareToSquareBB(j);
						break;
					}
				break;

			}
		}
	}

	char* epSquare = strtok(NULL, " ");


	if((epSquare != NULL) && (*epSquare != '-'))
		p->board.epSquare = squareToSquareBB(uciToSquare(epSquare));


	char* resetCount = strtok(NULL, " ");
	char* moveCount = strtok(NULL, " ");
	p->plyCount = (moveCount != NULL) ? 2 * (atoi(moveCount)-1) : 0;
	p->resetCount = (resetCount != NULL) ? atoi(resetCount) : 0;

	char* rMobAccrual = strtok(NULL, " ");

	p->board.checkers = checkers(&p->board, p->board.us, data);

	if(rMobAccrual != NULL)
		p->rMobAccrual = parseRMob(rMobAccrual);
	else
		p->rMobAccrual = accrualAfterReset(&p->board, data);

}

void moveToUci(Move* m, int isFRC, char* res)
{
	strncat(res,SquareToUci[squareBBToSquare(m->from)],2);
	int destinationSquare = squareBBToSquare(m->to);
	if(m->castles && (!isFRC))
		switch(destinationSquare)
		{
		case 0:
			destinationSquare=2;
			break;
		case 7:
			destinationSquare=6;

			break;
		case 56:
			destinationSquare=58;
			break;
		case 63:
			destinationSquare=62;
			break;
		}
	strncat(res,SquareToUci[destinationSquare],2);
	if(m->piece==1)
	{
		switch(m->pieceAfter)
		{
		case 2:
			strcat(res,"n");
			break;
		case 3:
			strcat(res,"b");
			break;
		case 4:
			strcat(res,"r");
			break;
		case 5:
			strcat(res,"q");
		}
	}
}

int uciToSquare(char* uci)
{
	int square=0;
	switch(*uci)
	{
	case 'b':
		square=1;
		break;
	case 'c':
		square=2;
		break;
	case 'd':
		square=3;
		break;
	case 'e':
		square=4;
		break;
	case 'f':
		square=5;
		break;
	case 'g':
		square=6;
		break;
	case 'h':
		square=7;
		break;
	}
	uci++;
	square += 8*(*uci-'0'-1);
	return square;
}

static int countLegalMoves(Board b, MovegenData* data)
{
	Move moves[250];
	int nMoves = generate(&b, moves, data), nLegal = 0;

	for(int i=0; i<nMoves; i++)
		if(makeMove(&b, &moves[i], data)) //undone by itself when it fails
		{
			undoMove(&b, &moves[i]);
			nLegal++;
		}

	return nLegal;
}

int accrualAfterReset(Board* b, MovegenData* data) //accrual of a position reached by a reset: what the side to play concedes in it
{
	Board noEp = *b;
	noEp.epSquare = 0; //as in the tables, en passant captures are not counted

	int nMoves = countLegalMoves(noEp, data);

	if(!nMoves && b->epSquare && countLegalMoves(*b, data)) //not a mate nor a stalemate
		return 0;

	return -(MAX_RMOB - 2*nMoves - (b->checkers ? 0 : 1));
}

int parseRMob(char* rMob) //reads what writeRMob writes, for instance g3.0 or -g12.5. 0 if it is something else
{
	int sign = (*rMob == '-') ? -1 : 1;

	if(*rMob == '-')
		rMob++;

	if((*rMob != 'g') || (rMob[1] < '0') || (rMob[1] > '9'))
		return 0;

	char* decimals;
	long objective = strtol(rMob + 1, &decimals, 10);

	if(objective > MAX_RMOB/2)
		return 0;

	int notCheck = (decimals[0] == '.') && (decimals[1] == '5');

	return sign * (MAX_RMOB - 2*(int)objective - notCheck);

}

void writeRMob(int rMob, char* res)
{
	int length=0;

	if(rMob<0)
	{
		res[0]='-';
		length++;
	}
	res[length]='g';
	length++;
	length += sprintf(&res[length], "%d", (MAX_RMOB - abs(rMob)) >> 1);
	res[length]='.';
	length++;
	res[length] = (abs(rMob) & 1) ? '5' : '0';
	length++;
	res[length]='\0';

}


int attacked(Board* b, uint64_t squares, int us, MovegenData* data) //checks if a group of squares is attacked
{


	uint64_t occupancy = (b->allPieces[0] | b->allPieces[1]) & ~squares;

	uint64_t squaresToCheck  =squares;

	while(squaresToCheck)
	{
		int square = pop_lsb(&squaresToCheck);
		if((data->pawnAttacks[square][us] & b->pieces[1][1-us]) | (data->knightAttacks[square] & b->pieces[2][1-us]) | (data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] & (b->pieces[3][1-us] | b->pieces[5][1-us]))
				| (data->rookAttacks[square][pext(occupancy,data->rookMasks[square])] & (b->pieces[4][1-us] | b->pieces[5][1-us])) | (data->kingAttacks[square] & b->pieces[0][1-us]))
			return 1;
	}

	return 0;
}

uint64_t checkers(Board* b, int us, MovegenData* data) //checkers on a board
{


	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];

	uint64_t square  = squareBBToSquare(b->pieces[0][us]);


	return (data->pawnAttacks[square][us] & b->pieces[1][1-us]) | (data->knightAttacks[square] & b->pieces[2][1-us]) | (data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] & (b->pieces[3][1-us] | b->pieces[5][1-us]))
				| (data->rookAttacks[square][pext(occupancy,data->rookMasks[square])] & (b->pieces[4][1-us] | b->pieces[5][1-us])) | (data->kingAttacks[square] & b->pieces[0][1-us]);

}


uint64_t checkersAfterMove(Board *b, Move *m, MovegenData* data) //assumes m is not en passant or castling
{
	uint64_t occupancy = (b->allPieces[b->us] ^ (m->from | m->to)) | b->allPieces[1-b->us];

	uint64_t square = squareBBToSquare(b->pieces[0][1-b->us]);

	b->pieces[m->piece][b->us] ^= m->from;

	b->pieces[m->pieceAfter][b->us] |= m->to;

	uint64_t res = (data->pawnAttacks[square][1-b->us] & b->pieces[1][b->us]) | (data->knightAttacks[square] & b->pieces[2][b->us]) | (data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] & (b->pieces[3][b->us] | b->pieces[5][b->us]))
			| (data->rookAttacks[square][pext(occupancy,data->rookMasks[square])] & (b->pieces[4][b->us] | b->pieces[5][b->us]));

	b->pieces[m->piece][b->us] |= m->from;

	b->pieces[m->pieceAfter][b->us] ^= m->to;

	return res;
}

void uciToMove(char* uci, Position* p, int isFRC, Move *m, MovegenData* data)
{
	m->castles = 0;
	m->twoSquarePawnMove = 0;
	m->enPassant = 0;
	m->piece=6;
	m->capturedPiece=6;

	if(!isFRC)
	{
		if(!strcmp(uci, "e1g1") && (p->board.pieces[0][0] & squareToSquareBB(4)))
		{
			m->from = squareToSquareBB(4);
			m->to = squareToSquareBB(7);
			goto special_work;
		}
		if(!strcmp(uci, "e1c1") && (p->board.pieces[0][0] & squareToSquareBB(4)))
		{
			m->from = squareToSquareBB(4);
			m->to = squareToSquareBB(0);
			goto special_work;
		}
		if(!strcmp(uci, "e8g8") && (p->board.pieces[0][1] & squareToSquareBB(60)))
		{
			m->from = squareToSquareBB(60);
			m->to = squareToSquareBB(63);
			goto special_work;
		}
		if(!strcmp(uci, "e8c8") && (p->board.pieces[0][1] & squareToSquareBB(60)))
		{
			m->from = squareToSquareBB(60);
			m->to = squareToSquareBB(56);
			goto special_work;
		}
	}

	char square[2];
	strncpy(square, uci, 2);
	m->from = squareToSquareBB(uciToSquare(square));
	strncpy(square,uci+2,2);
	m->to = squareToSquareBB(uciToSquare(square));

	special_work:

	//fill the needed information on the board

	for(int i=0; i<6; i++)
	{
		if(p->board.pieces[i][p->board.us] & m->from) {
			m->piece= i;
			break;
		}
	}

	m->castlingRooksBefore = p->board.castlingRooks;
	m->resetCountBefore = p->resetCount;
	m->rMobAccrualBefore = p->rMobAccrual;
	m->epSquareBefore = p->board.epSquare;
	m->captures = m->to & p->board.allPieces[1-p->board.us];

	if(m->captures)
	{
		for(int i=1; i<6; i++)

			if(p->board.pieces[i][1-p->board.us] & m->to) {
				m->capturedPiece = i;
				break;
			}
	}
	if(strlen(uci)==5)
	{
		switch(uci[4])
		{
		case 'q':
			m->pieceAfter = 5;
			break;
		case 'r':
			m->pieceAfter = 4;
			break;
		case 'b':
			m->pieceAfter = 3;
			break;
		case 'n':
			m->pieceAfter = 2;
			break;
		}
	}
	else
	{
		m->pieceAfter = m->piece;
	}
	if((p->board.pieces[0][p->board.us] & m->from) && (p->board.pieces[4][p->board.us] & m->to))
		m->castles = (m->to < m->from ? 1 : 2);

	if(m->to & p->board.epSquare)
	{
		m->enPassant = 1;
	}

	if((m->piece == 1) && !m->enPassant && !m->captures && (abs(squareBBToSquare(m->to) - squareBBToSquare(m->from)) != 8))
			m->twoSquarePawnMove = 1;

	if(m->to & p->board.epSquare)
	{
		m->enPassant = 1;
	}


	if(!m->enPassant)
		m->checkers = checkersAfterMove(&p->board, m, data);
	else
		m->checkers = 0;

}

int isBoardConsistent(Board* b, MovegenData* data)
{
	uint64_t correctAllPieces[2] = {0, 0};

	int res=1;

	for(int i=0;i<6;i++)
		for(int j=0;j<2;j++)
			correctAllPieces[j] |= b->pieces[i][j];

	if((correctAllPieces[0] != b->allPieces[0]) || (correctAllPieces[1] != b->allPieces[1]))
	{
		printf("Issue with all pieces\n");
		res=0;
	}

	if(b->checkers != checkers(b, b->us, data))
	{
		printf("Issue with is check\n");
		res=0;
	}


	if(b->castlingRooks & ~(((b->pieces[4][0] & RANK_BB[0])) | (b->pieces[4][1] | RANK_BB[7])))
	{
		printf("Issue with is castling rooks\n");
		res=0;
	}



	return res;
}

void graphicBitboard(uint64_t bitboard, char* res)
{
	strcpy(res, "x x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\nx x x x x x x x\n\n\0");
	uint64_t b = bitboard;
	while(b)
	{
		int square = pop_lsb(&b);
		res[(7 - rankFromSquare(square))*16 + fileFromSquare(square)*2] = 'o';
	}
}

uint64_t pinners(Board* b, int square, int us, MovegenData* data)
{
	uint64_t occupancy = (b->allPieces[0] | b->allPieces[1]) ^ squareToSquareBB(square);

	uint64_t kingSquare  = squareBBToSquare(b->pieces[0][us]);

	return ~b->checkers & ((data->bishopAttacks[kingSquare][pext(occupancy,data->bishopMasks[kingSquare])] & (b->pieces[3][1-us] | b->pieces[5][1-us]))
					| (data->rookAttacks[kingSquare][pext(occupancy,data->rookMasks[kingSquare])] & (b->pieces[4][1-us] | b->pieces[5][1-us])));


}

void inverseColors(Board* b, Board* newBoard)
{
	newBoard->us = 1 - b->us;
	for(int i=0;i<2;i++)
	{
		newBoard->allPieces[i] = bbFlipVertical(b->allPieces[1-i]);
		for(int j=0;j<6;j++)
			newBoard->pieces[j][i] = bbFlipVertical(b->pieces[j][1-i]);
	}
	newBoard->checkers = bbFlipVertical(b->checkers);
	newBoard->castlingRooks = bbFlipVertical(b->castlingRooks);
	newBoard->epSquare = bbFlipVertical(b->epSquare);
}

int checkLegal(Board* board, MovegenData* data)
{

	//Check legality of position

	//Side not to move is not in check
	if(checkers(board, 1 - board->us, data))
			return 0;

	return 1;

}

int checkExtra(Board* board, MovegenData* data)
{
	uint64_t occupation = board->allPieces[0] | board->allPieces[1];

	//Check physicality of the position

	board->checkers = checkers(board, board->us, data);

	//No more than two checkers and no more than one checker per movement type


	uint64_t checkers = board->checkers;
	int kingSquare = squareBBToSquare(board->pieces[0][board->us]);



	if(popcnt(checkers) > 2)
		return 0;

	if(popcnt(checkers&data->knightAttacks[kingSquare]) > 1)
		return 0;

	if(popcnt(checkers&data->rookAttacks[kingSquare][pext(occupation, data->rookMasks[kingSquare])]) > 1)
		return 0;

	if(popcnt(checkers&data->bishopAttacks[kingSquare][pext(occupation, data->bishopMasks[kingSquare])]) > 1)
		return 0;


	return 1;
}

void applySymmetry(Board* b, int (*symmetry)(int))
{
	for(int i=0; i < 2; i++)
	{
		for(int j = 0; j < 6; j++)
		{
			b->pieces[j][i] = applyBBSymmetry(b->pieces[j][i], symmetry);
		}
		b->allPieces[i] = applyBBSymmetry(b->allPieces[i], symmetry);
	}


	b->checkers = applyBBSymmetry(b->checkers, symmetry);

}

void applySymmetry2(Board* b, uint64_t (*symmetry)(uint64_t))
{
	for(int i=0; i < 2; i++)
	{
		for(int j = 0; j < 6; j++)
		{
			b->pieces[j][i] = symmetry(b->pieces[j][i]);
		}
		b->allPieces[i] = symmetry(b->allPieces[i]);
	}

	b->checkers = symmetry(b->checkers);
}

uint64_t applyBBSymmetry(uint64_t bb, int (*symmetry)(int))
{
	uint64_t res = 0;

	while(bb)
		res |= squareToSquareBB(symmetry(pop_lsb(&bb)));

	return res;
}

void initZobrist()
{
	uint64_t seed = 15415827674861557125uLL;

	for(int i=0; i<6; i++)
		for(int j=0; j<2;j++)
			for(int s=0;s<64;s++)
			{
				seed=rand64(seed);
				pieceZobrist[i][j][s]=seed;
			}

	for(int i=0; i<65; i++)
	{
		seed=rand64(seed);
		epZobrist[i]=seed;
		seed=rand64(seed);
		castlingZobrist[i]=seed;
	}
}

uint64_t boardZobrist(Board* board)
{
	uint64_t res = pieceZobrist[0][0][squareBBToSquare(board->pieces[0][0])] ^ pieceZobrist[0][0][squareBBToSquare(board->pieces[0][1])];
	for(int i=1;i<6;i++)
		for(int j=0;j<2;j++)
		{
			uint64_t bb = board->pieces[i][j];
			while(bb)
			{
				res ^= pieceZobrist[i][j][pop_lsb(&bb)];
			}
		}

	res ^= epZobrist[ctz(board->epSquare)];

	uint64_t bb = board->castlingRooks;
	while(bb)
		res ^= castlingZobrist[pop_lsb(&bb)];

	return res;
}
