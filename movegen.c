/*
 * movegen.c
 *
 *  Created on: Nov 20, 2024
 *      Author: david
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

int generate2(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	int incremental = generate_captures(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_en_passant(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_promotions(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_castling(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_pawn_moves(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_non_resets(b, m, data);
	count+=incremental;
	m+=incremental;

	return count;
}

int generate_resets(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	int incremental = generate_captures(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_promotions(b, m, data);
	count+=incremental;
	m+=incremental;

	incremental = generate_pawn_moves(b, m, data);
	count+=incremental;
	m+=incremental;

	return count;
}

int generate_promotions(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	uint64_t pieces=b->pieces[5][b->us];
	uint64_t validTargets = ~ (b->allPieces[b->us] | b->allPieces[1-b->us]);
	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);

	switch(popcnt(b->checkers))
	{
	case 0:
		break;
	case 1:
		int checker = squareBBToSquare(b->checkers);
		validTargets &= b->checkers | data->betweenBB[checker][kingSquare];
		break;
	default:
		return 0;
	}

	uint64_t promotionRank = b->us ? RANK_BB[1] : RANK_BB[6];

	// Pawn promotion moves


	pieces = b->pieces[1][b->us] & promotionRank;

	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);

		//Moves

		uint64_t attacks = goodDestinations & (b->us ? from >> 8 : from << 8) & validTargets;

		if(attacks)
		{
			uint64_t to = squareToSquareBB(pop_lsb(&attacks));
			for(int j=5; j>1; j--)
			{
			m->from = from;
			m->to = to;
			m->piece = 1;
			m->pieceAfter = j;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 1;
			m->checkers = checkersAfterMove(b,m,data);
			count++;
			m++;
			}
		}
	}

		return count;
}

int generate_en_passant(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	uint64_t pieces=b->pieces[5][b->us];
	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);

	if(popcnt(b->checkers) >= 2)
		return 0;

	// Pawn non-promotion moves

	uint64_t promotionRank = b->us ? RANK_BB[1] : RANK_BB[6];

	pieces=b->pieces[1][b->us] & ~ promotionRank;



	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);

		//En-passant capture

		if((data->pawnAttacks[square][b->us] & b->epSquare & goodDestinations) && (!b->checkers || ((b->us ? b->epSquare << 8 : b->epSquare >> 8) & b->checkers))) //Special case where en-passant can remove a check
		{
			m->from = from;
			m->to = b->epSquare;
			m->piece = 1;
			m->pieceAfter = 1;
			m->enPassant = 1;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 0;
			count++;
			m++;
		}
	}

	return count;
}

int generate_pawn_moves(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	uint64_t pieces=b->pieces[5][b->us];
	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];
	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);
	uint64_t validTargets = ~ (b->allPieces[b->us] | b->allPieces[1-b->us]);

	switch(popcnt(b->checkers))
	{
	case 0:
		break;
	case 1:
		int checker = squareBBToSquare(b->checkers);
		validTargets &= b->checkers | data->betweenBB[checker][kingSquare];
		break;
	default:
		return 0;
	}

	// Pawn non-promotion moves

	uint64_t promotionRank = b->us ? RANK_BB[1] : RANK_BB[6];

	pieces=b->pieces[1][b->us] & ~ promotionRank;




	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);

		goodDestinations &= validTargets;

		//Pawn single step moves

		uint64_t attacks = (b->us ? from >> 8 : from << 8) & ~ occupancy;

		if(attacks)
		{
			if(attacks & goodDestinations)
			{
				m->from = from;
				m->to = attacks;
				m->piece = 1;
				m->pieceAfter = 1;
				m->enPassant = 0;
				m->twoSquarePawnMove = 0;
				m->castles = 0;
				m->captures = 0;
				m->safe = 1;
				m->checkers = checkersAfterMove(b,m,data);
				count++;
				m++;
			}


			//Potential double step pawn move

			attacks = (b->us ? attacks >> 8 : attacks << 8) & ~ occupancy & goodDestinations;


			if(attacks && (b->us ? (from & RANK_BB[6]): (from & RANK_BB[1])))
			{
				m->from = from;
				m->to = attacks;
				m->piece = 1;
				m->pieceAfter = 1;
				m->enPassant = 0;
				m->twoSquarePawnMove = 1;
				m->castles = 0;
				m->captures = 0;
				m->safe = 1;
				m->checkers = checkersAfterMove(b,m,data);
				count++;
				m++;
			}
		}
	}

	return count;

}

int generate_non_resets(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	uint64_t pieces=b->pieces[5][b->us];
	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];
	uint64_t validTargets = ~ (b->allPieces[b->us] | b->allPieces[1-b->us]);
	uint64_t validKingTargets = validTargets;
	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);
	int theirKingSquare = squareBBToSquare(b->pieces[0][1-b->us]);

	switch(popcnt(b->checkers))
	{
	case 0:
		break;
	case 1:
		int checker = squareBBToSquare(b->checkers);
		validTargets &= b->checkers | data->betweenBB[checker][kingSquare];
		validKingTargets &= b->checkers | ~data->betweenBB[checker][kingSquare];
		break;
	default:
		goto multicheck;
	}

	uint64_t bishopAttacksFromTheirKing = data->bishopAttacks[theirKingSquare][pext(occupancy,data->bishopMasks[theirKingSquare])];
	uint64_t rookAttacksFromTheirKing = data->rookAttacks[theirKingSquare][pext(occupancy,data->rookMasks[theirKingSquare])];

	//Queen moves

	uint64_t checkingSquares =  bishopAttacksFromTheirKing | rookAttacksFromTheirKing ;

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];
		uint64_t from = squareToSquareBB(square);

		uint64_t attacks = goodDestinations & (data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] | data->rookAttacks[square][pext(occupancy,data->rookMasks[square])]) & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 5;
			m->pieceAfter = 5;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 1;
			m->checkers=m->to & checkingSquares;
			count++;
			m++;
		}
	}




	//Rook moves

	checkingSquares = rookAttacksFromTheirKing;

	pieces=b->pieces[4][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t discoveryCheck = data->bishopAttacks[theirKingSquare][pext(occupancy & ~from,data->bishopMasks[theirKingSquare])] & (b->pieces[3][b->us] | b->pieces[5][b->us]);
		uint64_t attacks = goodDestinations & data->rookAttacks[square][pext(occupancy,data->rookMasks[square])] & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 4;
			m->pieceAfter = 4;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 1;
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}
	}


	//Bishop moves

	checkingSquares = bishopAttacksFromTheirKing;

	pieces=b->pieces[3][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];
		uint64_t discoveryCheck = data->rookAttacks[theirKingSquare][pext(occupancy & ~from,data->rookMasks[theirKingSquare])] & (b->pieces[4][b->us] | b->pieces[5][b->us]);
		uint64_t attacks = goodDestinations & data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 3;
			m->pieceAfter = 3;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 1;
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}
	}




	// Knight moves

	checkingSquares = data->knightAttacks[theirKingSquare];

	pieces=b->pieces[2][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		uint64_t pinner = pinners(b, square, b->us, data);
		uint64_t attacks = pinner ? 0 : data->knightAttacks[square] & validTargets;
		uint64_t discoveryCheck = (data->rookAttacks[theirKingSquare][pext(occupancy & ~from,data->rookMasks[theirKingSquare])] & (b->pieces[4][b->us] | b->pieces[5][b->us])) | (data->bishopAttacks[theirKingSquare][pext(occupancy & ~from,data->bishopMasks[theirKingSquare])] & (b->pieces[3][b->us] | b->pieces[5][b->us]));
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 2;
			m->pieceAfter = 2;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 1;
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}

	}

multicheck:

	uint64_t from = squareToSquareBB(kingSquare);
	uint64_t attacks = data->kingAttacks[kingSquare] & ~ b->allPieces[b->us] & ~ data->kingAttacks[theirKingSquare] & validKingTargets;

	while(attacks)
	{
		m->from = from;
		m->to = squareToSquareBB(pop_lsb(&attacks));
		m->piece = 0;
		m->pieceAfter = 0;
		m->enPassant = 0;
		m->twoSquarePawnMove = 0;
		m->castles = 0;
		m->captures = 0;
		m->safe = 0;
		m->checkers = checkersAfterMove(b,m,data);
		count++;
		m++;
	}

	return count;

}




int generate_captures(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	uint64_t pieces=b->pieces[5][b->us];
	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];
	uint64_t validTargets = b->allPieces[1-b->us];
	uint64_t validKingTargets = validTargets;
	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);
	int theirKingSquare = squareBBToSquare(b->pieces[0][1-b->us]);

	switch(popcnt(b->checkers))
	{
	case 0:
		break;
	case 1:
		int checker = squareBBToSquare(b->checkers);
		validTargets &= b->checkers | data->betweenBB[checker][kingSquare];
		validKingTargets &= b->checkers | ~data->betweenBB[checker][kingSquare];
		break;
	default:
		goto multicheck;
	}

	uint64_t bishopAttacksFromTheirKing = data->bishopAttacks[theirKingSquare][pext(occupancy,data->bishopMasks[theirKingSquare])];
	uint64_t rookAttacksFromTheirKing = data->rookAttacks[theirKingSquare][pext(occupancy,data->rookMasks[theirKingSquare])];

	//Queen moves

	uint64_t checkingSquares =  bishopAttacksFromTheirKing | rookAttacksFromTheirKing ;

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];
		uint64_t from = squareToSquareBB(square);

		uint64_t attacks = b->allPieces[1-b->us] & goodDestinations & (data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] | data->rookAttacks[square][pext(occupancy,data->rookMasks[square])]) & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 5;
			m->pieceAfter = 5;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
			m->checkers=m->to & checkingSquares;
			count++;
			m++;
		}
	}




	//Rook moves

	checkingSquares = rookAttacksFromTheirKing;

	pieces=b->pieces[4][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t discoveryCheck = data->bishopAttacks[theirKingSquare][pext(occupancy & ~from,data->bishopMasks[theirKingSquare])] & (b->pieces[3][b->us] | b->pieces[5][b->us]);
		uint64_t attacks = goodDestinations & data->rookAttacks[square][pext(occupancy,data->rookMasks[square])] & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 4;
			m->pieceAfter = 4;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}
	}


	//Bishop moves

	checkingSquares = bishopAttacksFromTheirKing;

	pieces=b->pieces[3][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];
		uint64_t discoveryCheck = data->rookAttacks[theirKingSquare][pext(occupancy & ~from,data->rookMasks[theirKingSquare])] & (b->pieces[4][b->us] | b->pieces[5][b->us]);
		uint64_t attacks = goodDestinations & data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 3;
			m->pieceAfter = 3;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}
	}




	// Knight moves

	checkingSquares = data->knightAttacks[theirKingSquare];

	pieces=b->pieces[2][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		uint64_t pinner = pinners(b, square, b->us, data);
		uint64_t attacks = pinner ? 0 : data->knightAttacks[square] & validTargets;
		uint64_t discoveryCheck = (data->rookAttacks[theirKingSquare][pext(occupancy & ~from,data->rookMasks[theirKingSquare])] & (b->pieces[4][b->us] | b->pieces[5][b->us])) | (data->bishopAttacks[theirKingSquare][pext(occupancy & ~from,data->bishopMasks[theirKingSquare])] & (b->pieces[3][b->us] | b->pieces[5][b->us]));
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 2;
			m->pieceAfter = 2;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}

	}


	uint64_t promotionRank = b->us ? RANK_BB[1] : RANK_BB[6];

	// Pawn promotion moves


	pieces = b->pieces[1][b->us] & promotionRank;

	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);

		//Captures

		uint64_t attacks = goodDestinations & data->pawnAttacks[square][b->us] & validTargets;
		while(attacks)
		{
			uint64_t to = squareToSquareBB(pop_lsb(&attacks));
			int capturedPiece = 0;
			for(int i=2; i<6; i++)
				if(b->pieces[i][1-b->us] & to) {
					capturedPiece = i;
					break;
				}
			for(int j=5; j>1; j--)
			{
			m->from = from;
			m->to = to;
			m->piece = 1;
			m->pieceAfter = j;
			m->capturedPiece = capturedPiece;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;

			m->checkers = checkersAfterMove(b,m,data);
			count++;
			m++;
			}
		}

	}



	// Pawn non-promotion moves

	pieces=b->pieces[1][b->us] & ~ promotionRank;



	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);



		//Pawn captures

		goodDestinations &= validTargets;

		uint64_t attacks = data->pawnAttacks[square][b->us] & goodDestinations;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 1;
			m->pieceAfter = 1;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
			m->checkers = checkersAfterMove(b,m,data);
			count++;
			m++;
		}


	}

multicheck:

	//Normal king moves

	uint64_t from = squareToSquareBB(kingSquare);
	uint64_t attacks = data->kingAttacks[kingSquare] & ~ b->allPieces[b->us] & ~ data->kingAttacks[theirKingSquare] & validKingTargets;

	while(attacks)
	{
		m->from = from;
		m->to = squareToSquareBB(pop_lsb(&attacks));
		m->piece = 0;
		m->pieceAfter = 0;
		m->enPassant = 0;
		m->twoSquarePawnMove = 0;
		m->castles = 0;
		m->captures = 1;
		m->safe = 0;
		for(int i=1; i<6; i++)
			if(b->pieces[i][1-b->us] & m->to) {
				m->capturedPiece = i;
				break;
			}
		m->checkers = checkersAfterMove(b,m,data);
		count++;
		m++;
	}

	return count;

}

int generate_castling(Board* b, Move* move, MovegenData* data)
{
	int count=0;
	Move* m=move;

	if(b->checkers)
		return 0;

	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);
	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];

	// Castling

		uint64_t castlingRooks = b->castlingRooks & (b->us ? RANK_BB[7] : RANK_BB[0]);

		while(castlingRooks)
		{
			int square = pop_lsb(&castlingRooks);
			m->castles = (square < kingSquare ? 1 : 2);
			int leftMost, rightMost;
			if(m->castles == 1)
			{
				if(b->us)
				{
					leftMost = min(square, 58);
					rightMost = max(kingSquare, 59);
				}
				else
				{
					leftMost = min(square, 2);
					rightMost = max(kingSquare, 3);
				}
			}
			else
			{
				if(b->us)
				{
					leftMost = min(kingSquare, 61);
					rightMost = max(square, 62);
				}
				else
				{
					leftMost = min(kingSquare, 5);
					rightMost = max(square, 6);
				}
			}

			uint64_t to = squareToSquareBB(square);
			if(!((data->betweenBB[leftMost][rightMost] ^ b->pieces[0][b->us] ^ to) & occupancy))
			{
				m->from = b->pieces[0][b->us];
				m->to = to;

				m->safe = 0;
				count++;
				m++;
			}
		}

		return count;
}

int generate(Board* b, Move* move, MovegenData* data)
{

	int count=0;
	Move* m=move;

	uint64_t pieces=b->pieces[5][b->us];
	uint64_t occupancy = b->allPieces[0] | b->allPieces[1];
	uint64_t validTargets = ~ b->allPieces[b->us];
	uint64_t validKingTargets = validTargets;
	int kingSquare = squareBBToSquare(b->pieces[0][b->us]);
	int theirKingSquare = squareBBToSquare(b->pieces[0][1-b->us]);

	switch(popcnt(b->checkers))
	{
	case 0:
		break;
	case 1:
		int checker = squareBBToSquare(b->checkers);
		validTargets &= b->checkers | data->betweenBB[checker][kingSquare];
		validKingTargets &= b->checkers | ~data->betweenBB[checker][kingSquare];
		goto evasions;
	default:
		goto multicheck;
	}



	// Castling

	uint64_t castlingRooks = b->castlingRooks & (b->us ? RANK_BB[7] : RANK_BB[0]);

	while(castlingRooks)
	{
		int square = pop_lsb(&castlingRooks);
		m->castles = (square < kingSquare ? 1 : 2);
		int leftMost, rightMost;
		if(m->castles == 1)
		{
			if(b->us)
			{
				leftMost = min(square, 58);
				rightMost = max(kingSquare, 59);
			}
			else
			{
				leftMost = min(square, 2);
				rightMost = max(kingSquare, 3);
			}
		}
		else
		{
			if(b->us)
			{
				leftMost = min(kingSquare, 61);
				rightMost = max(square, 62);
			}
			else
			{
				leftMost = min(kingSquare, 5);
				rightMost = max(square, 6);
			}
		}

		uint64_t to = squareToSquareBB(square);
		if(!((data->betweenBB[leftMost][rightMost] ^ b->pieces[0][b->us] ^ to) & occupancy))
		{
			m->from = b->pieces[0][b->us];
			m->to = to;

			m->safe = 0;
			count++;
			m++;
		}
	}


evasions:

	uint64_t bishopAttacksFromTheirKing = data->bishopAttacks[theirKingSquare][pext(occupancy,data->bishopMasks[theirKingSquare])];
	uint64_t rookAttacksFromTheirKing = data->rookAttacks[theirKingSquare][pext(occupancy,data->rookMasks[theirKingSquare])];

	//Queen moves

	uint64_t checkingSquares =  bishopAttacksFromTheirKing | rookAttacksFromTheirKing ;

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];
		uint64_t from = squareToSquareBB(square);

		uint64_t attacks = goodDestinations & (data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] | data->rookAttacks[square][pext(occupancy,data->rookMasks[square])]) & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 5;
			m->pieceAfter = 5;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = m->to & b->allPieces[1-b->us];
			m->safe = 1;
			if(m->captures)
			{
				for(int i=1; i<6; i++)
					if(b->pieces[i][1-b->us] & m->to) {
						m->capturedPiece = i;
						break;
					}
			}
			m->checkers=m->to & checkingSquares;
			count++;
			m++;
		}
	}




	//Rook moves

	checkingSquares = rookAttacksFromTheirKing;

	pieces=b->pieces[4][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t discoveryCheck = data->bishopAttacks[theirKingSquare][pext(occupancy & ~from,data->bishopMasks[theirKingSquare])] & (b->pieces[3][b->us] | b->pieces[5][b->us]);
		uint64_t attacks = goodDestinations & data->rookAttacks[square][pext(occupancy,data->rookMasks[square])] & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 4;
			m->pieceAfter = 4;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = m->to & b->allPieces[1-b->us];
			m->safe = 1;
			if(m->captures)
			{
				for(int i=1; i<6; i++)
					if(b->pieces[i][1-b->us] & m->to) {
						m->capturedPiece = i;
						break;
					}
			}
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}
	}


	//Bishop moves

	checkingSquares = bishopAttacksFromTheirKing;

	pieces=b->pieces[3][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];
		uint64_t discoveryCheck = data->rookAttacks[theirKingSquare][pext(occupancy & ~from,data->rookMasks[theirKingSquare])] & (b->pieces[4][b->us] | b->pieces[5][b->us]);
		uint64_t attacks = goodDestinations & data->bishopAttacks[square][pext(occupancy,data->bishopMasks[square])] & validTargets;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 3;
			m->pieceAfter = 3;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = m->to & b->allPieces[1-b->us];
			m->safe = 1;
			if(m->captures)
			{
				for(int i=1; i<6; i++)
					if(b->pieces[i][1-b->us] & m->to) {
						m->capturedPiece = i;
						break;
					}
			}
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}
	}




	// Knight moves

	checkingSquares = data->knightAttacks[theirKingSquare];

	pieces=b->pieces[2][b->us];

	while(pieces)
	{
		int square = pop_lsb(&pieces);
		uint64_t from = squareToSquareBB(square);
		uint64_t pinner = pinners(b, square, b->us, data);
		uint64_t attacks = pinner ? 0 : data->knightAttacks[square] & validTargets;
		uint64_t discoveryCheck = (data->rookAttacks[theirKingSquare][pext(occupancy & ~from,data->rookMasks[theirKingSquare])] & (b->pieces[4][b->us] | b->pieces[5][b->us])) | (data->bishopAttacks[theirKingSquare][pext(occupancy & ~from,data->bishopMasks[theirKingSquare])] & (b->pieces[3][b->us] | b->pieces[5][b->us]));
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 2;
			m->pieceAfter = 2;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = m->to & b->allPieces[1-b->us];
			m->safe = 1;
			if(m->captures)
			{
				for(int i=1; i<6; i++)
					if(b->pieces[i][1-b->us] & m->to) {
						m->capturedPiece = i;
						break;
					}
			}
			m->checkers = (checkingSquares & m->to) | discoveryCheck;
			count++;
			m++;
		}

	}


	uint64_t promotionRank = b->us ? RANK_BB[1] : RANK_BB[6];

	// Pawn promotion moves


	pieces = b->pieces[1][b->us] & promotionRank;

	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);

		//Captures

		uint64_t attacks = goodDestinations & data->pawnAttacks[square][b->us] & b->allPieces[1-b->us]  & validTargets;
		while(attacks)
		{
			uint64_t to = squareToSquareBB(pop_lsb(&attacks));
			int capturedPiece = 0;
			for(int i=2; i<6; i++)
				if(b->pieces[i][1-b->us] & to) {
					capturedPiece = i;
					break;
				}
			for(int j=5; j>1; j--)
			{
			m->from = from;
			m->to = to;
			m->piece = 1;
			m->pieceAfter = j;
			m->capturedPiece = capturedPiece;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;

			m->checkers = checkersAfterMove(b,m,data);
			count++;
			m++;
			}
		}



		//Moves

		attacks = goodDestinations & (b->us ? from >> 8 : from << 8) & ~ occupancy & validTargets;

		if(attacks)
		{
			uint64_t to = squareToSquareBB(pop_lsb(&attacks));
			for(int j=5; j>1; j--)
			{
			m->from = from;
			m->to = to;
			m->piece = 1;
			m->pieceAfter = j;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 1;
			m->checkers = checkersAfterMove(b,m,data);
			count++;
			m++;
			}
		}


	}



	// Pawn non-promotion moves

	pieces=b->pieces[1][b->us] & ~ promotionRank;



	while(pieces)
	{
		int square = pop_lsb(&pieces);

		int pinner = squareBBToSquare(pinners(b, square, b->us, data));
		uint64_t goodDestinations = data->betweenBB[kingSquare][pinner];

		uint64_t from = squareToSquareBB(square);

		//En-passant capture

		if((data->pawnAttacks[square][b->us] & b->epSquare & goodDestinations) && (!b->checkers || ((b->us ? b->epSquare << 8 : b->epSquare >> 8) & b->checkers))) //Special case where en-passant can remove a check
		{
			m->from = from;
			m->to = b->epSquare;
			m->piece = 1;
			m->pieceAfter = 1;
			m->enPassant = 1;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 0;
			m->safe = 0;
			count++;
			m++;
		}

		//Pawn captures

		goodDestinations &= validTargets;

		uint64_t attacks = data->pawnAttacks[square][b->us] & b->allPieces[1-b->us] & goodDestinations;
		while(attacks)
		{
			m->from = from;
			m->to = squareToSquareBB(pop_lsb(&attacks));
			m->piece = 1;
			m->pieceAfter = 1;
			m->enPassant = 0;
			m->twoSquarePawnMove = 0;
			m->castles = 0;
			m->captures = 1;
			m->safe = 1;
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
			m->checkers = checkersAfterMove(b,m,data);
			count++;
			m++;
		}

		//Pawn single step moves

		attacks = (b->us ? from >> 8 : from << 8) & ~ occupancy;

		if(attacks)
		{
			if(attacks & goodDestinations)
			{
				m->from = from;
				m->to = attacks;
				m->piece = 1;
				m->pieceAfter = 1;
				m->enPassant = 0;
				m->twoSquarePawnMove = 0;
				m->castles = 0;
				m->captures = 0;
				m->safe = 1;
				m->checkers = checkersAfterMove(b,m,data);
				count++;
				m++;
			}

			//Potential double step pawn move

			attacks = (b->us ? attacks >> 8 : attacks << 8) & ~ occupancy & goodDestinations;


			if(attacks && (b->us ? (from & RANK_BB[6]): (from & RANK_BB[1])))
			{
				m->from = from;
				m->to = attacks;
				m->piece = 1;
				m->pieceAfter = 1;
				m->enPassant = 0;
				m->twoSquarePawnMove = 1;
				m->castles = 0;
				m->captures = 0;
				m->safe = 1;
				m->checkers = checkersAfterMove(b,m,data);
				count++;
				m++;
			}
		}


	}

multicheck:

	//Normal king moves

	uint64_t from = squareToSquareBB(kingSquare);
	uint64_t attacks = data->kingAttacks[kingSquare] & ~ b->allPieces[b->us] & ~ data->kingAttacks[theirKingSquare] & validKingTargets;

	while(attacks)
	{
		m->from = from;
		m->to = squareToSquareBB(pop_lsb(&attacks));
		m->piece = 0;
		m->pieceAfter = 0;
		m->enPassant = 0;
		m->twoSquarePawnMove = 0;
		m->castles = 0;
		m->captures = m->to & b->allPieces[1-b->us];
		m->safe = 0;
		if(m->captures)
		{
			for(int i=1; i<6; i++)
				if(b->pieces[i][1-b->us] & m->to) {
					m->capturedPiece = i;
					break;
				}
		}
		m->checkers = checkersAfterMove(b,m,data);
		count++;
		m++;
	}






	return count;

}



int printMoves(Board* b, Move *m, int count, char* s)
{
	Move* ptr = m;
	int n=0;
	for(int i=0; i<count; i++)
	{
		if(ptr->safe)
		{
			moveToUci(ptr, 0, s);
			strcat(s," ");
			n++;
		}
		else if(makeMove(b, ptr, movegenData[thisNode]))
		{
			moveToUci(ptr, 0, s);
			strcat(s," ");
			undoMove(b, ptr);
			n++;
		}
		ptr++;
	}
	return n;
}

uint64_t perftPrint(Board* b, int n, char* str)
{


	uint64_t res=0;
	Move m[256];
	char empty[6];
	empty[0]='\0';

	int start=strlen(str);
	str[start]=' ';

	int count = generate(b, m, movegenData[thisNode]);

	if(n==1)
	{
		for(int i=0; i<count; i++)
		{
			printf("%" PRIu64 " ", b->checkers);
			if(m[i].safe)
			{
				moveToUci(&m[i], 0, empty);
				printf("%s %s safe %d\n", str, empty, b->checkers==0);
				empty[0]='\0';
				res++;
			}
			else
			{
				if(makeMove(b, &m[i], movegenData[thisNode]))
				{
					moveToUci(&m[i], 0, empty);
					printf("%s %s %d ", str, empty, m[i].checkersBefore==0);
					empty[0]='\0';
					res++;
					undoMove(b, &m[i]);
					printf("%d\n", b->checkers==0);
				}

			}
		}
	}
	else
	{
		for(int i=0; i<count; i++)
		{
			if(makeMove(b, &m[i], movegenData[thisNode]))
			{
					str[start+1]='\0';
					moveToUci(&m[i], 0, str);
					res+=perftPrint(b, n-1, str);
					undoMove(b,&m[i]);
					str[start+1]='\0';
			}
		}
	}


	return res;

}

uint64_t perft(Board* b, int n)
{
	if(n < 1)
		return 1;


	uint64_t res=0;
	Move m[256];

	int count = generate(b, m, movegenData[thisNode]);

	if(n==1)
	{
		for(int i=0; i<count; i++)
		{
			if(m[i].safe)
				res++;
			else
			{
				if(makeMove(b, &m[i], movegenData[thisNode]))
				{
					res++;
					undoMove(b, &m[i]);
				}

			}
		}
	}
	else
	{
		for(int i=0; i<count; i++)
		{
			if(makeMove(b, &m[i], movegenData[thisNode]))
			{
					res+=perft(b, n-1);
					undoMove(b,&m[i]);
			}
		}
	}


	return res;

}

uint64_t perft2(Board* b, int n)
{
	if(n < 1)
		return 1;


	uint64_t res=0;
	Move m[256];

	int count = generate2(b, m, movegenData[thisNode]);

	if(n==1)
	{
		for(int i=0; i<count; i++)
		{
			if(m[i].safe)
				res++;
			else
			{
				if(makeMove(b, &m[i], movegenData[thisNode]))
				{
					res++;
					undoMove(b, &m[i]);
				}

			}
		}
	}
	else
	{
		for(int i=0; i<count; i++)
		{
			if(makeMove(b, &m[i], movegenData[thisNode]))
			{
					res+=perft2(b, n-1);
					undoMove(b,&m[i]);
			}
		}
	}


	return res;

}

uint64_t perftRoot(Board* b, int n, char* str)
{
	Move m[256];
	char s[6] = "";

	int count = generate(b, m, movegenData[thisNode]);
	uint64_t total = 0;

	for(int i=0; i<count; i++)
	{
		if(makeMove(b, &m[i], movegenData[thisNode]))
		{
			uint64_t res = perft(b, n-1);
			moveToUci(&m[i], 1, s);
			str += sprintf(str, "%s : %" PRIu64 "\n", s, res);
			*s='\0';
			undoMove(b, &m[i]);
			total +=res;
		}
	}

	return total;

}

uint64_t perftRoot2(Board* b, int n, char* str)
{
	Move m[256];
	char s[6] = "";

	int count = generate2(b, m, movegenData[thisNode]);
	uint64_t total = 0;

	for(int i=0; i<count; i++)
	{
		if(makeMove(b, &m[i], movegenData[thisNode]))
		{
			uint64_t res = perft2(b, n-1);
			moveToUci(&m[i], 1, s);
			str += sprintf(str, "%s : %" PRIu64 "\n", s, res);
			*s='\0';
			undoMove(b, &m[i]);
			total +=res;
		}
	}

	return total;

}

