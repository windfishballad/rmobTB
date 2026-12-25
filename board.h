/*
 * board.h
 *
 *  Created on: Nov 9, 2024
 *      Author: windfishballad
 */

#ifndef BOARD_H_
#define BOARD_H_

#include <stdint.h>
#include <stdlib.h>
#include <byteswap.h>

#include "types.h"


extern const uint64_t FILE_BB[8];
extern const uint64_t COLUMN_BB[8];
extern const char SquareToUci[64][2];
extern const char FileToUci[16];
extern const char Pieces[12];
extern const char startPosFen[];


extern const uint64_t RANK_BB[8];
extern const uint64_t FILE_BB[8];

extern uint64_t pieceZobrist[6][2][64];
extern uint64_t epZobrist[65];
extern uint64_t castlingZobrist[65];

typedef struct MovegenData
{
	uint64_t pawnAttacks[SQUARE_NB][2]; //white and black
	uint64_t knightAttacks[SQUARE_NB];
	uint64_t bishopAttacks[SQUARE_NB][512];
	uint64_t bishopMasks[SQUARE_NB];
	uint64_t rookAttacks[SQUARE_NB][4096];
	uint64_t rookMasks[SQUARE_NB];
	uint64_t kingAttacks[SQUARE_NB];
	uint64_t betweenBB[SQUARE_NB+1][SQUARE_NB+1];
} MovegenData;

extern MovegenData** movegenData;

typedef struct Board {
	uint64_t pieces[PIECE_NB][2];  //king, pawn, knight, bishop, rook, queen
	uint64_t allPieces[2]; //all white and all black pieces
	uint64_t epSquare;
	uint64_t castlingRooks;
	uint64_t checkers; //bitboard of checkers
	int us; //side to play 0 white 1 black
} Board;

typedef struct Move { //rich move structure to make do/undo move easy
	int piece;
	uint64_t from;
	uint64_t to;
	int pieceAfter; //useful for promotions. Repeats piece otherwise
	uint64_t captures;
	int castles;  //1 queenside 2 kingside
	int twoSquarePawnMove;
	int capturedPiece;
	int enPassant;
	int safe; //moving a non-pinned piece
	uint64_t checkers; //not filled for en-passant moves
	uint64_t checkersBefore;
	uint64_t epSquareBefore;
	uint64_t castlingRooksBefore;
	int resetCountBefore;
	int rMobAccrualBefore;
} Move;

typedef struct NullMove {
	uint64_t epSquareBefore;
	int rMobAccrualBefore;
} NullMove;

typedef struct Position {
	Board board;
	int plyCount;
	int resetCount;
	int rMobAccrual;
} Position;

static inline void nullMove(Board *b) {
	b->epSquare = 0;
	b->us = 1 - b->us;
}

static inline void posNullMove(Position *p) {
	nullMove(&p->board);
	p->plyCount++;
	p->resetCount ++;
}

static inline void posUndoNullMove(Position* p, NullMove* m) {
	p->plyCount--;
	p->board.epSquare = m->epSquareBefore;
	p->board.us = 1 - p->board.us;
	p->resetCount--;
	p->rMobAccrual = m->rMobAccrualBefore;
}
static inline uint64_t squareToSquareBB(int square) {
	return ((uint64_t) 1) << square;
}

static inline int squareBBToSquare(uint64_t squareBB) {
	return ctz(squareBB);
}

static inline int fileFromSquare(int square) {
	return square & 7;
}

static inline int rankFromSquare(int square) {
	return square >> 3;
}

static inline int squareFromCoordinates(int coordinates[2]) {
	return coordinates[0] + (coordinates[1] << 3);
}

int destination(int square, int offset[2]);

void initAttacks();

void initZobrist();

uint64_t diagonalAttacks(int square, uint64_t occupancy);

uint64_t straightAttacks(int square, uint64_t occupancy);

int makeMove(Board *b, Move *m, MovegenData* data); //1 if success, 0 if failure

int posMakeMove(Position *p, Move *m, MovegenData* data); //1 if success, 0 if failure

void undoMove(Board* b, Move* m);

void posUndoMove(Position* p, Move* m);

void fenToPos(char* fen, Position* p, MovegenData* data);

void posToFen(Position* p, int isFRC, char* res);

void boardToFen(Board* b, int isFRC, char* res);

void graphicBoard(Board* b, char* res);

void moveToUci(Move* m, int isFRC, char* res);

void uciToMove(char* uci, Position* p, int isFRC, Move *m, MovegenData* data);

int uciToSquare(char* uci);

int accrualAfterReset(Board* b, MovegenData* data);

int parseRMob(char* rMob);

void writeRMob (int rMob, char* res);

int attacked(Board* b, uint64_t squares, int us, MovegenData* data);

int isBoardConsistent(Board* b, MovegenData* data); //debug function

void graphicBitboard(uint64_t bitboard, char* res);

uint64_t boardZobrist(Board* b);

void resetMove(Move *m);

uint64_t checkers(Board *b, int us, MovegenData* data);

uint64_t checkersAfterMove(Board *b, Move *m, MovegenData* data);

uint64_t pinners(Board* b, int square, int us, MovegenData* data);

uint64_t checkersAfterMove(Board *b, Move *m, MovegenData* data);

void inverseColors(Board* b, Board* newBoard);

static inline uint64_t bbFlipVertical(uint64_t bb)
{
	return __bswap_64(bb);
}

static inline uint64_t bbFlipDiag(uint64_t bb) //copied from chessprogramming wiki
{
	uint64_t res=bb;
	uint64_t t;
	const uint64_t k1 = (uint64_t) 0x5500550055005500;
	const uint64_t k2 = (uint64_t) 0x3333000033330000;
	const uint64_t k4 = (uint64_t) 0x0f0f0f0f00000000;
	t = k4 & (res ^ (res << 28));
	res ^= t ^ ( t >> 28);
	t = k2 & (res ^ (res << 14));
	res ^= t ^ (t >> 14);
	t = k1 & (res ^ (res <<7));
	res ^= t ^ (t>>7);
	return res;
}

static inline uint64_t bbFlipHorizontal(uint64_t bb) //copied from chessprogramming wiki
{
	uint64_t res=bb;
	const uint64_t k1 = (uint64_t) 0x5555555555555555;
	const uint64_t k2 = (uint64_t) 0x3333333333333333;
	const uint64_t k4 = (uint64_t) 0x0f0f0f0f0f0f0f0f;
	res = ((res >> 1) & k1) | ((res & k1) << 1);
	res = ((res >> 2) & k2) | ((res & k2) << 2);
	res = ((res >> 4) & k4) | ((res & k4) << 4);
	return res;
}

static inline uint64_t bbFlipAntiDiag(uint64_t bb) //copied from chessprogramming wiki
{
	uint64_t res=bb;
	uint64_t t;
	const uint64_t k1 = (uint64_t) 0xaa00aa00aa00aa00;
	const uint64_t k2 = (uint64_t) 0xcccc0000cccc0000;
	const uint64_t k4 = (uint64_t) 0xf0f0f0f00f0f0f0f;
	t = res ^ (res << 36);
	res ^= k4 & (t ^ (res >> 36));
	t = k2 & (res ^ (res << 18));
	res ^= t ^ (t >> 18);
	t = k1 & (res ^ (res <<9));
	res ^= t ^ (t>>9);
	return res;
}

void applySymmetry(Board* b, int (*symmetry)(int));

void applySymmetry2(Board* b, uint64_t (*symmetry2)(uint64_t));

uint64_t applyBBSymmetry(uint64_t bb, int (*symmetry)(int));

static inline int squareFlipVertical(int square)
{
	return square ^ 56;
}

static inline int squareFlipHorizontal(int square)
{
	return square ^ 7;
}

static inline int squareFlipDiag(int square)
{
	return ((square >> 3) | (square << 3)) & 63;
}

static inline int squareFlipAntiDiag(int square)
{
	return (((square >> 3) | (square << 3)) & 63) ^ 63;
}

static inline int squareRotate90(int square)
{
	return squareFlipAntiDiag(squareFlipVertical(square));
}

static inline uint64_t bbRotate90(uint64_t bb)
{
	return bbFlipAntiDiag(bbFlipVertical(bb));
}

static inline int squareRotate180(int square)
{
	return squareFlipHorizontal(squareFlipVertical(square));
}

static inline uint64_t bbRotate180(uint64_t bb)
{
	return bbFlipHorizontal(bbFlipVertical(bb));
}


static inline int squareRotate270(int square)
{
	return squareFlipHorizontal(squareFlipDiag(square));
}

static inline uint64_t bbRotate270(uint64_t bb)
{
	return bbFlipHorizontal(bbFlipDiag(bb));
}

static inline int squareIdentity(int square)
{
	return square;
}

static inline uint64_t bbIdentity(uint64_t bb)
{
	return bb;
}

static inline int cardinality(Board* b)
{
	return popcnt(b->allPieces[0]) + popcnt(b->allPieces[1]);
}

int checkExtra(Board* b, MovegenData* data);

int checkLegal(Board* b, MovegenData* data);

static inline int isEqual(Board* b, Board* b2)
{
	if(b->us != b2->us)
		return 0;
	if(b->checkers != b2->checkers)
			return 0;

	if(b->epSquare != b2->epSquare)
				return 0;

	if(b->castlingRooks!= b2->castlingRooks)
					return 0;

	for(int i=0; i < 2; i++)
	{
		if(b->allPieces[i] != b2->allPieces[i])
			return 0;
		for(int j=0; j<6; j++)
			if(b->pieces[j][i] != b2->pieces[j][i])
				return 0;
	}

	return 1;

}

static inline void boardInit(Board* b)
{
	b->epSquare = 0;
	b->castlingRooks = 0;
}


static inline void copyBoard(Board* b, Board* b2)
{
	b2->us = b->us;
	b2->checkers = b->checkers;
	b2->epSquare = b->epSquare;
	b2->castlingRooks = b->castlingRooks;
	for(int i=0; i<2; i++)
	{
		b2->allPieces[i] = b->allPieces[i];
		for(int j=0; j<6; j++)
			b2->pieces[j][i] = b->pieces[j][i];
	}
}



#endif /* BOARD_H_ */
