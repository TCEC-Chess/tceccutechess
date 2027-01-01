/*
 * rmobprobe.c - probing of reset mobility tablebases, see rmobprobe.h
 *
 * The order of the positions in the files is the "slow index" of rmobTB, file formats are described in its tbcompress.h,
 * tbpairs.h and tbgen.h. This file compiles as C or C++, and depends on liblzma and POSIX (mmap, pthread).
 */

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <lzma.h>

#include "rmobprobe.h"

#define popcount(b) __builtin_popcountll(b)
#define lsb(b) __builtin_ctzll(b)
#define BB(square) (((uint64_t) 1) << (square))

/* ---------------------------------------------- File format ---------------------------------------------- */

#define FILE_MAGIC 0x43425452u
#define MAX_BLOCK_POSITIONS (1u << 24)
#define RANK_STEP 64u /* positions between two stored ranks in a block of extra data */
#define XTRA_TRACKS 0x8000u /* the value is the accrual itself */
#define XTRA_DIFFERENCES 1 /* mode of a block */
#define XTRA_INDEPENDENT 255 /* instead of the number of entries */

enum { TYPE_RMOB, TYPE_DTO, TYPE_XTRA, TYPES };

static const char* const extensions[TYPES] = {"rmob", "dto", "xtra"};
static const uint32_t versions[TYPES] = {2, 1, 2};

typedef struct FileHeader
{
	uint32_t magic, version, type, blockPositions;
	uint64_t size[2];
	uint64_t nBlocks;
	uint8_t material[2][5];
	uint8_t padding[6];
} FileHeader;

typedef struct FileBlock
{
	uint64_t offset;
	uint32_t compressedSize;
	uint32_t rawSize;
} FileBlock;

typedef struct PairsHeader /* of a block of scores */
{
	uint32_t nSymbols, nText, symbolBits, spanLog;
} PairsHeader;

typedef struct Table
{
	uint8_t material[2][5]; /* pawns, knights, bishops, rooks, queens of the strong side (White in the files) and of the other */
	int pawnful, symmetric;
	int lead[2]; /* per side to play: 0 none, 1-4 single piece of the side to play, 5-8 of the other side */
	uint64_t groupSize[2][4]; /* per side to play and number of kings and lead piece on ranks 2 to 7 */
	uint64_t size[2];
	const uint8_t* map[TYPES];
	size_t mapSize[TYPES];
	int inMemory[TYPES]; /* given to rmob_add, not mapped from a file */
	uint32_t blockSize[TYPES]; /* in positions */
	struct Block** kept[TYPES]; /* all the blocks read so far, only if RMOB_CACHE_MB is 0. Not used for scores */
} Table;

static Table* tables[32768]; /* by material key */

/* ------------------------------------------------ Indexing ------------------------------------------------ */

#define RIGHT_HALF 0xf0f0f0f0f0f0f0f0ull
#define PAWN_REGION 0x00ffffffffffff00ull
#define ANTIDIAGONAL 0x0102040810204080ull
#define ABOVE_ANTIDIAGONAL 0xfefcf8f0e0c08000ull
#define FIRST_OCTANT 0x0000000000103070ull
#define FIRST_RAY 0x0000000010204080ull

#define LEADS 6 /* none, N, B, R, Q of the side to play, any piece of the other side */

static uint32_t binomials[65][5];
static uint8_t kingSlot[2][64]; /* rank of the square of the white king in its region, pawnless and pawnful */
static uint32_t* kingRanks[2][LEADS][2];
static uint32_t kingSizes[2][LEADS][5]; /* pawnless: [0]. Pawnful: first rank per number of pieces on ranks 2 to 7 */
static int indexReady;

static int flipVertical(int s) { return s ^ 56; }
static int flipHorizontal(int s) { return s ^ 7; }
static int flipAntidiagonal(int s) { return (((s >> 3) | (s << 3)) & 63) ^ 63; }

static uint64_t mapSquares(uint64_t bb, int (*map)(int))
{
	uint64_t res = 0;
	for(; bb; bb &= bb - 1)
		res |= BB(map(lsb(bb)));
	return res;
}

static uint64_t belowAntidiagonal(void) { return ~(ABOVE_ANTIDIAGONAL | ANTIDIAGONAL); }

static uint64_t stepAttacks(int square, const int (*steps)[2], int nSteps, int slide, uint64_t occupied)
{
	uint64_t res = 0;
	for(int i = 0; i < nSteps; i++)
	{
		int file = (square & 7) + steps[i][0], rank = (square >> 3) + steps[i][1];
		while((file >= 0) && (file < 8) && (rank >= 0) && (rank < 8))
		{
			res |= BB(8 * rank + file);
			if(!slide || (occupied & BB(8 * rank + file)))
				break;
			file += steps[i][0];
			rank += steps[i][1];
		}
	}
	return res;
}

static const int kingSteps[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}}; /* rook steps, then bishop steps */
static const int knightSteps[8][2] = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};

static uint64_t kingAttacks(int s) { return stepAttacks(s, kingSteps, 8, 0, 0); }
static uint64_t knightAttacks(int s) { return stepAttacks(s, knightSteps, 8, 0, 0); }
static uint64_t rookAttacks(int s, uint64_t occupied) { return stepAttacks(s, kingSteps, 4, 1, occupied); }
static uint64_t bishopAttacks(int s, uint64_t occupied) { return stepAttacks(s, kingSteps + 4, 4, 1, occupied); }

/* Numbers the placements of the kings and the lead piece in the same order as the generator */

static void fillKingRanks(int pawnful, int side, uint64_t whiteKings, uint64_t blackKings, uint64_t leadSquares, uint32_t next[LEADS], uint32_t* keys[LEADS])
{
	int bits = pawnful ? 5 : 4;
	uint64_t first = side ? blackKings : whiteKings; /* king of the side to play */
	uint64_t second = side ? whiteKings : blackKings;

	for(uint64_t a = first; a; a &= a - 1)
	{
		int king = lsb(a);
		for(int lead = 0; lead < LEADS; lead++)
		{
			for(uint64_t p = lead ? leadSquares & ~BB(king) : 1; p; p &= p - 1)
			{
				int piece = lsb(p);
				uint64_t excluded = kingAttacks(king) | BB(king);

				if(lead)
					excluded |= BB(piece);

				/* The side to play can't attack the other king. Only adjacent squares are excluded for sliding pieces */
				if(lead == 1)
					excluded |= knightAttacks(piece);
				else if(lead == 2)
					excluded |= bishopAttacks(piece, ~(uint64_t) 0);
				else if(lead == 3)
					excluded |= rookAttacks(piece, ~(uint64_t) 0);
				else if(lead == 4)
					excluded |= kingAttacks(piece);

				for(uint64_t b = second & ~excluded; b; b &= b - 1)
				{
					int white = side ? lsb(b) : king, black = side ? king : lsb(b);
					keys[lead][next[lead]++] = kingSlot[pawnful][white] | ((uint32_t) black << bits) | (lead ? (uint32_t) piece << (bits + 6) : 0);
				}
			}
		}
	}
}

static int initIndex(void)
{
	if(indexReady)
		return 1;

	for(int n = 0; n <= 64; n++)
	{
		binomials[n][0] = 1;
		for(int k = 1; k < 5; k++)
			binomials[n][k] = n ? binomials[n-1][k-1] + binomials[n-1][k] : 0;
	}

	int slot = 0, squareOf[2][32];
	memset(squareOf, 0, sizeof(squareOf));

	for(int pawnful = 0; pawnful < 2; pawnful++)
	{
		slot = 0;
		for(uint64_t b = pawnful ? RIGHT_HALF : (FIRST_OCTANT | FIRST_RAY); b; b &= b - 1)
		{
			squareOf[pawnful][slot] = lsb(b);
			kingSlot[pawnful][lsb(b)] = (uint8_t) slot++;
		}
	}

	uint32_t* keys[LEADS];
	uint32_t* storage = (uint32_t*) malloc(LEADS * 131072 * sizeof(uint32_t));
	if(!storage)
		return 0;

	for(int lead = 0; lead < LEADS; lead++)
		keys[lead] = storage + lead * 131072;

	memset(kingSizes, 0, sizeof(kingSizes));

	for(int pawnful = 0; pawnful < 2; pawnful++)
		for(int side = 0; side < 2; side++)
		{
			uint32_t count[LEADS] = {0, 0, 0, 0, 0, 0};

			if(pawnful)
				fillKingRanks(1, side, RIGHT_HALF, ~(uint64_t) 0, ~(uint64_t) 0, count, keys);
			else
			{
				fillKingRanks(0, side, FIRST_OCTANT, ~(uint64_t) 0, ~(uint64_t) 0, count, keys);
				fillKingRanks(0, side, FIRST_RAY, ABOVE_ANTIDIAGONAL, ~(uint64_t) 0, count, keys);
				fillKingRanks(0, side, FIRST_RAY, ANTIDIAGONAL, ABOVE_ANTIDIAGONAL | ANTIDIAGONAL, count, keys);
			}

			for(int lead = 0; lead < LEADS; lead++)
			{
				int bits = pawnful ? 5 : 4;
				size_t entries = (size_t) 1 << (bits + (lead ? 12 : 6));

				if(!kingRanks[pawnful][lead][side])
					kingRanks[pawnful][lead][side] = (uint32_t*) malloc(entries * sizeof(uint32_t));
				uint32_t* ranks = kingRanks[pawnful][lead][side];
				if(!ranks)
				{
					free(storage);
					return 0;
				}
				memset(ranks, 0xff, entries * sizeof(uint32_t));

				if(!pawnful)
				{
					kingSizes[0][lead][0] = count[lead];
					for(uint32_t i = 0; i < count[lead]; i++)
						ranks[keys[lead][i]] = i;
					continue;
				}

				/* With pawns, placements are grouped by the number of these pieces on ranks 2 to 7 */

				uint32_t next = 0;
				for(int group = 0; group < 4; group++)
				{
					kingSizes[1][lead][group] = next;
					for(uint32_t i = 0; i < count[lead]; i++)
					{
						uint32_t key = keys[lead][i];
						uint64_t placed = BB(squareOf[1][key & 31]) | BB((key >> 5) & 63);
						if(lead)
							placed |= BB(key >> 11);
						if(popcount(placed & PAWN_REGION) == group)
							ranks[key] = next++;
					}
				}
				kingSizes[1][lead][4] = next;
			}
		}

	free(storage);
	indexReady = 1;
	return 1;
}

/* Rank of a set of squares among the sets with as many elements, in lexicographic order. available are the squares they can use */

static uint32_t rankSquares(uint64_t squares, uint64_t available)
{
	int n = popcount(available), k = popcount(squares);
	uint32_t res = binomials[n][k] - 1;
	for(; squares; squares &= squares - 1, k--)
		res -= binomials[n - 1 - popcount(available & (BB(lsb(squares)) - 1))][k];
	return res;
}

static int isLead(const Table* t, int us, int color, int piece)
{
	return t->lead[us] && (t->lead[us] == (color == us ? piece : piece + 4));
}

static void initTable(Table* t, const uint8_t material[2][5])
{
	static const int priority[4] = {2, 3, 1, 4};

	memset(t, 0, sizeof(Table));
	memcpy(t->material, material, sizeof(t->material));
	t->pawnful = material[0][0] + material[1][0] > 0;
	t->symmetric = !memcmp(material[0], material[1], 5);

	for(int us = 0; us < 2; us++)
	{
		for(int own = 0; own < 2; own++)
			for(int i = 0; i < 4; i++)
				if(material[own ? us : 1 - us][priority[i]] == 1)
					t->lead[us] = priority[i] + (own ? 0 : 4);

		if(us && t->symmetric)
			continue;

		int lead = t->lead[us] > 5 ? 5 : t->lead[us];

		for(int group = 0; group < (t->pawnful ? 4 : 1); group++)
		{
			uint64_t size = t->pawnful ? kingSizes[1][lead][group + 1] - kingSizes[1][lead][group] : kingSizes[0][lead][0];
			int placed = lead ? 3 : 2, onPawnRanks = group;

			for(int color = 0; color < 2; color++)
			{
				size *= binomials[48 - onPawnRanks][material[color][0]];
				onPawnRanks += material[color][0];
				placed += material[color][0];
			}

			for(int color = 0; color < 2; color++)
				for(int piece = 1; piece < 5; piece++)
					if(!isLead(t, us, color, piece))
					{
						size *= binomials[64 - placed][material[color][piece]];
						placed += material[color][piece];
					}

			t->groupSize[us][group] = size;
			t->size[us] += size;
		}
	}
}

/* Position with the strong side as White. pieces: king, pawns, knights, bishops, rooks, queens */

typedef struct Board
{
	uint64_t pieces[6][2];
	int us;
} Board;

static void transform(Board* b, int (*map)(int))
{
	for(int piece = 0; piece < 6; piece++)
		for(int color = 0; color < 2; color++)
			b->pieces[piece][color] = mapSquares(b->pieces[piece][color], map);
}

static uint64_t leadSquare(const Table* t, const Board* b)
{
	int lead = t->lead[b->us];
	return !lead ? 0 : lead < 5 ? b->pieces[lead + 1][b->us] : b->pieces[lead - 3][1 - b->us];
}

/* Tells whether a pawnless position with White's king on the antidiagonal has to be reflected */

static int needsReflection(const Table* t, const Board* b)
{
	uint64_t below = belowAntidiagonal();
	uint64_t lead = leadSquare(t, b);

	if(!(b->pieces[0][1] & ANTIDIAGONAL))
		return (b->pieces[0][1] & below) != 0;
	if(lead && !(lead & ANTIDIAGONAL))
		return (lead & below) != 0;

	for(int color = 0; color < 2; color++)
		for(int piece = 2; piece < 6; piece++)
		{
			uint64_t reflected = mapSquares(b->pieces[piece][color] & ABOVE_ANTIDIAGONAL, flipAntidiagonal);
			uint64_t direct = b->pieces[piece][color] & below;
			uint64_t different = reflected ^ direct;

			/* The first square decides. If one set runs out first, the other one has the difference */
			while(direct && reflected)
			{
				int s = lsb(direct), r = lsb(reflected);
				if(s != r)
					return s < r;
				direct &= direct - 1;
				reflected &= reflected - 1;
			}
			if(different)
				return direct != 0;
		}

	return 0;
}

/* Returns 0 if the position can't be in the table */

static int positionIndex(const Table* t, Board* b, uint64_t* index)
{
	if(!(b->pieces[0][0] & RIGHT_HALF))
		transform(b, flipHorizontal);

	if(!t->pawnful)
	{
		if(b->pieces[0][0] >> 32)
			transform(b, flipVertical);
		if((b->pieces[0][0] & ABOVE_ANTIDIAGONAL) || ((b->pieces[0][0] & ANTIDIAGONAL) && needsReflection(t, b)))
			transform(b, flipAntidiagonal);
	}

	int us = b->us, bits = t->pawnful ? 5 : 4;
	int lead = t->lead[us] > 5 ? 5 : t->lead[us];
	uint64_t leadBB = leadSquare(t, b);
	uint64_t placed = b->pieces[0][0] | b->pieces[0][1] | leadBB;

	uint32_t key = kingSlot[t->pawnful][lsb(b->pieces[0][0])] | ((uint32_t) lsb(b->pieces[0][1]) << bits);
	if(lead)
		key |= (uint32_t) lsb(leadBB) << (bits + 6);

	uint32_t rank = kingRanks[t->pawnful][lead][us][key];
	if(rank == UINT32_MAX)
		return 0;

	uint64_t res = us ? t->size[0] : 0;
	uint64_t scale = kingSizes[0][lead][0];

	if(t->pawnful)
	{
		int group = popcount(placed & PAWN_REGION);
		for(int i = 0; i < group; i++)
			res += t->groupSize[us][i];
		rank -= kingSizes[1][lead][group];
		scale = kingSizes[1][lead][group + 1] - kingSizes[1][lead][group];
	}

	res += rank;

	for(int color = 0; color < 2; color++)
	{
		uint64_t available = PAWN_REGION & ~placed;
		res += scale * rankSquares(b->pieces[1][color], available);
		scale *= binomials[popcount(available)][t->material[color][0]];
		placed |= b->pieces[1][color];
	}

	for(int color = 0; color < 2; color++)
		for(int piece = 1; piece < 5; piece++)
			if(!isLead(t, us, color, piece))
			{
				res += scale * rankSquares(b->pieces[piece + 1][color], ~placed);
				scale *= binomials[popcount(~placed)][t->material[color][piece]];
				placed |= b->pieces[piece + 1][color];
			}

	*index = res;
	return res < t->size[0] + t->size[1];
}

/* ------------------------------------------- Cache of decompressed blocks ------------------------------------------- */

/*
 * For distances and extra data only, scores are decoded directly from the file.
 * The size can be set when compiling. With 0, blocks are never evicted and are found without any lock: this is the fastest for many
 * threads, if the memory can hold all the blocks which are going to be used. rmob_free releases them.
 */

#ifndef RMOB_CACHE_MB
#define RMOB_CACHE_MB 256
#endif

#define SHARDS 16
#define SHARD_BYTES (((size_t) RMOB_CACHE_MB << 20) / SHARDS) /* a block in use is kept whatever its size */

typedef struct Block
{
	struct Block* previous;
	struct Block* next;
	const Table* table;
	uint64_t number;
	int type;
	int users; /* protected by the lock of the shard */
	int cached;
	size_t rawSize;
	size_t bytes;
	uint32_t* ranks; /* extra data: number of entries before each group of RANK_STEP positions */
	uint8_t* raw;
} Block;

typedef struct Shard
{
	pthread_mutex_t lock;
	Block* newest;
	Block* oldest;
	size_t bytes;
} Shard;

static Shard shards[SHARDS];
static pthread_once_t shardsOnce = PTHREAD_ONCE_INIT;

static void initShards(void)
{
	for(int i = 0; i < SHARDS; i++)
		pthread_mutex_init(&shards[i].lock, NULL);
}

static Shard* shardOf(const Table* t, int type, uint64_t number)
{
	uint64_t h = ((uint64_t) (uintptr_t) t >> 4) * 0x9e3779b97f4a7c15ull + number * 0xc2b2ae3d27d4eb4full + (uint64_t) type * 0x165667b19e3779f9ull;
	return &shards[(h ^ (h >> 32)) % SHARDS];
}

static void freeBlock(Block* block)
{
	free(block->raw);
	free(block->ranks);
	free(block);
}

static void unlinkBlock(Shard* shard, Block* block)
{
	if(block->previous) block->previous->next = block->next; else shard->newest = block->next;
	if(block->next) block->next->previous = block->previous; else shard->oldest = block->previous;
}

static void linkNewest(Shard* shard, Block* block)
{
	block->previous = NULL;
	block->next = shard->newest;
	if(shard->newest) shard->newest->previous = block; else shard->oldest = block;
	shard->newest = block;
}

static uint64_t blockPositions(const Table* t, int type, uint64_t number)
{
	uint64_t left = t->size[0] + t->size[1] - number * t->blockSize[type];
	return left < t->blockSize[type] ? left : t->blockSize[type];
}

/* Finds a block in the file, returns 0 if this is not possible */

static int locateBlock(const Table* t, int type, uint64_t number, FileBlock* info)
{
	memcpy(info, t->map[type] + sizeof(FileHeader) + number * sizeof(FileBlock), sizeof(FileBlock));
	return (info->offset <= t->mapSize[type]) && (info->compressedSize <= t->mapSize[type] - info->offset);
}

/* Number of entries of a position in a block of extra data of n positions, for a conceded (beta = 0) or a secured (beta = 1) accrual */

static uint32_t xtraCount(const uint8_t* raw, uint64_t n, uint64_t i, int beta)
{
	uint8_t count = raw[1 + (beta ? n : 0) + i];
	return !beta && (count == XTRA_INDEPENDENT) ? 0 : count;
}

/* Decompresses a block, returns NULL if anything is wrong with it */

static Block* readBlock(const Table* t, int type, uint64_t number)
{
	FileBlock info;
	uint64_t n = blockPositions(t, type, number);

	if(!locateBlock(t, type, number, &info))
		return NULL;
	if((type == TYPE_DTO && info.rawSize != 2 * n) || (type == TYPE_XTRA && (info.rawSize < 1 + 2 * n || (info.rawSize - 1 - 2 * n) % 4)))
		return NULL;

	Block* block = (Block*) calloc(1, sizeof(Block));
	if(!block)
		return NULL;

	block->table = t;
	block->type = type;
	block->number = number;
	block->rawSize = info.rawSize;
	block->raw = (uint8_t*) malloc(info.rawSize);

	uint64_t memoryLimit = UINT64_MAX;
	size_t in = 0, out = 0;

	if(!block->raw || (lzma_stream_buffer_decode(&memoryLimit, 0, NULL, t->map[type] + info.offset, &in, info.compressedSize, block->raw, &out, info.rawSize) != LZMA_OK) || (out != info.rawSize))
	{
		freeBlock(block);
		return NULL;
	}

	size_t nRanks = 0;

	if(type == TYPE_XTRA)
	{
		uint32_t rank = 0;
		nRanks = (size_t) (n / RANK_STEP + 1);
		block->ranks = (uint32_t*) malloc(nRanks * sizeof(uint32_t));
		if(block->ranks)
			for(uint64_t i = 0; i < n; i++)
			{
				if(!(i % RANK_STEP))
					block->ranks[i / RANK_STEP] = rank;
				rank += xtraCount(block->raw, n, i, 0) + xtraCount(block->raw, n, i, 1);
			}
		if(!block->ranks || (block->raw[0] > XTRA_DIFFERENCES) || (rank != (info.rawSize - 1 - 2 * n) / 4))
		{
			freeBlock(block);
			return NULL;
		}
	}

	block->bytes = sizeof(Block) + info.rawSize + nRanks * sizeof(uint32_t);
	return block;
}

static Block* findBlock(Shard* shard, const Table* t, int type, uint64_t number)
{
	for(Block* block = shard->newest; block; block = block->next)
		if((block->number == number) && (block->table == t) && (block->type == type))
			return block;
	return NULL;
}

/* Returns the block of a position, which stays valid until it is released */

static Block* acquireBlock(const Table* t, int type, uint64_t index)
{
	if(!t->map[type])
		return NULL;

	uint64_t number = index / t->blockSize[type];

	if(!RMOB_CACHE_MB)
	{
		Block* kept = __atomic_load_n(&t->kept[type][number], __ATOMIC_ACQUIRE);
		if(!kept && (kept = readBlock(t, type, number)))
		{
			Block* other = NULL;
			if(!__atomic_compare_exchange_n(&t->kept[type][number], &other, kept, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
			{
				freeBlock(kept); /* another thread was faster */
				kept = other;
			}
		}
		return kept;
	}

	Shard* shard = shardOf(t, type, number);

	pthread_mutex_lock(&shard->lock);
	Block* block = findBlock(shard, t, type, number);
	if(block)
	{
		block->users++;
		if(block != shard->newest)
		{
			unlinkBlock(shard, block);
			linkNewest(shard, block);
		}
	}
	pthread_mutex_unlock(&shard->lock);

	if(block)
		return block;

	Block* created = readBlock(t, type, number); /* without the lock, as this is slow */
	if(!created)
		return NULL;

	pthread_mutex_lock(&shard->lock);
	block = findBlock(shard, t, type, number); /* another thread may have been faster */
	if(!block)
	{
		block = created;
		created = NULL;
		block->cached = 1;
		linkNewest(shard, block);
		shard->bytes += block->bytes;
	}
	block->users++;

	Block* unused = NULL;
	while((shard->bytes > SHARD_BYTES) && (shard->oldest != block))
	{
		Block* oldest = shard->oldest;
		unlinkBlock(shard, oldest);
		shard->bytes -= oldest->bytes;
		oldest->cached = 0;
		if(!oldest->users) /* otherwise freed by its last user */
		{
			oldest->next = unused;
			unused = oldest;
		}
	}
	pthread_mutex_unlock(&shard->lock);

	while(unused)
	{
		Block* next = unused->next;
		freeBlock(unused);
		unused = next;
	}
	if(created)
		freeBlock(created);

	return block;
}

static void releaseBlock(Block* block)
{
	if(!RMOB_CACHE_MB)
		return;

	Shard* shard = shardOf(block->table, block->type, block->number);

	pthread_mutex_lock(&shard->lock);
	int last = !--block->users && !block->cached;
	pthread_mutex_unlock(&shard->lock);

	if(last)
		freeBlock(block);
}

/* ----------------------------------------------- Reading values ----------------------------------------------- */

/*
 * Decodes a single score, straight from the file. The text of the block is a list of symbols with the same number of bits. Each
 * stands for a score or for two other symbols. The index tells which one holds the first position of the span: from there, skip
 * symbols until the one holding the position, then go down to its score.
 * Damaged data may give a wrong score, but never a read out of the block nor an endless loop.
 */

static int readRmob(const Table* t, uint64_t index, int* rmob)
{
	FileBlock info;
	PairsHeader h;

	if(!t->map[TYPE_RMOB] || !locateBlock(t, TYPE_RMOB, index / t->blockSize[TYPE_RMOB], &info) || (info.compressedSize < sizeof(PairsHeader)))
		return 0;

	const uint8_t* data = t->map[TYPE_RMOB] + info.offset;
	uint32_t i = (uint32_t) (index % t->blockSize[TYPE_RMOB]);
	memcpy(&h, data, sizeof(PairsHeader));

	if((h.nSymbols > 4096) || (h.symbolBits > 12) || (h.spanLog > 16) || (i >= info.rawSize))
		return 0;

	const uint8_t* symbols = data + sizeof(PairsHeader);
	const uint8_t* spans = symbols + h.nSymbols * sizeof(uint32_t);
	const uint8_t* text = spans + ((size_t) ((info.rawSize - 1) >> h.spanLog) + 1) * sizeof(uint32_t);

	if((size_t) (text - data) + ((uint64_t) h.nText * h.symbolBits + 7) / 8 + 8 > info.compressedSize)
		return 0;

	uint32_t span, symbol, mask = (1u << h.symbolBits) - 1;
	memcpy(&span, spans + (size_t) (i >> h.spanLog) * sizeof(uint32_t), sizeof(uint32_t));

	uint32_t left = (span & 255) + (i & ((1u << h.spanLog) - 1)); /* scores to skip */
	uint64_t bit = (uint64_t) (span >> 8) * h.symbolBits, end = (uint64_t) h.nText * h.symbolBits;

	for(;; bit += h.symbolBits)
	{
		uint64_t word;
		if(bit >= end)
			return 0;
		memcpy(&word, text + bit / 8, sizeof(uint64_t));
		uint32_t rank = (uint32_t) (word >> (bit % 8)) & mask;
		if(rank >= h.nSymbols)
			return 0;
		memcpy(&symbol, symbols + rank * sizeof(uint32_t), sizeof(uint32_t));
		if(left <= symbol >> 24)
			break;
		left -= (symbol >> 24) + 1;
	}

	while(symbol >> 24)
	{
		uint32_t half, rank = symbol & 4095, other = (symbol >> 12) & 4095, length = symbol >> 24;
		if((rank >= h.nSymbols) || (other >= h.nSymbols))
			return 0;
		memcpy(&half, symbols + rank * sizeof(uint32_t), sizeof(uint32_t));
		if(left > half >> 24)
		{
			left -= (half >> 24) + 1;
			memcpy(&half, symbols + other * sizeof(uint32_t), sizeof(uint32_t));
		}
		if((half >> 24) >= length)
			return 0;
		symbol = half;
	}

	*rmob = (int) (symbol & 255) - 128;
	return 1;
}

static int readDto(const Table* t, uint64_t index, int* dto)
{
	Block* block = acquireBlock(t, TYPE_DTO, index);
	if(!block)
		return 0;
	uint64_t i = index % t->blockSize[TYPE_DTO];
	*dto = block->raw[i] | (block->raw[block->rawSize / 2 + i] << 8);
	releaseBlock(block);
	return 1;
}

/* Value of a position with an accrual, see tbcompress.h in rmobTB. dto can be NULL if it is not needed */

static int readSeasoned(const Table* t, uint64_t index, int accrual, int* rmob, int* dto)
{
	int fresh, level = accrual > 0 ? accrual : -accrual;

	if(!t->map[TYPE_XTRA] || !readRmob(t, index, &fresh))
		return 0;

	/* An accrual lower than the score after a reset makes no difference */

	if(level < (fresh > 0 ? fresh : -fresh))
	{
		*rmob = fresh;
		return !dto || readDto(t, index, dto);
	}

	Block* block = acquireBlock(t, TYPE_XTRA, index);
	if(!block)
		return 0;

	const uint8_t* raw = block->raw;
	uint64_t i = index % t->blockSize[TYPE_XTRA], n = blockPositions(t, TYPE_XTRA, block->number);
	int needsFreshDto = 0, ok = 1;

	if(raw[1 + i] == XTRA_INDEPENDENT)
	{
		*rmob = fresh;
		needsFreshDto = 1;
		if(dto)
			*dto = 0;
	}
	else
	{
		size_t total = (size_t) (block->rawSize - 1 - 2 * n) / 4, begin = block->ranks[i / RANK_STEP];
		for(uint64_t j = i - i % RANK_STEP; j < i; j++)
			begin += xtraCount(raw, n, j, 0) + xtraCount(raw, n, j, 1);

		const uint8_t* accruals = raw + 1 + 2 * n;
		const uint8_t* scores = accruals + total;
		const uint8_t* dtoLow = accruals + 2 * total;
		const uint8_t* dtoHigh = accruals + 3 * total; /* with the flag */

		/* Entries for a conceded accrual come first, then the ones for a secured accrual. Both start from the highest accrual */

		if(accrual > 0)
			begin += xtraCount(raw, n, i, 0);
		size_t end = begin + xtraCount(raw, n, i, accrual > 0), next = begin; /* first entry whose accrual is lower than the one given */
		while((next < end) && (accruals[next] >= level))
			next++;

		if((next == begin) || (dtoHigh[next - 1] & (XTRA_TRACKS >> 8))) /* the value is the accrual itself, also before the first entry */
		{
			*rmob = accrual;
			if(dto)
				*dto = 0;
		}
		else
		{
			int differences = raw[0] == XTRA_DIFFERENCES;
			*rmob = ((scores[next - 1] + (differences ? fresh + 128 : 0)) & 255) - 128;
			if(dto)
				*dto = dtoLow[next - 1] | ((dtoHigh[next - 1] & 7) << 8);
			needsFreshDto = differences;
		}
	}

	releaseBlock(block);

	if(dto && needsFreshDto)
	{
		int freshDto;
		ok = readDto(t, index, &freshDto);
		*dto = (*dto + freshDto) & 2047;
	}
	return ok;
}

/* ------------------------------------------------- Positions ------------------------------------------------- */

static int materialKey(const uint8_t material[2][5])
{
	int res = 0, n = 0;
	for(int color = 0; color < 2; color++)
	{
		for(int piece = 4; piece >= 0; piece--)
			for(int i = 0; i < material[color][piece]; i++)
				res |= (piece + 1) << (3 * n++);
		if(!color)
			res |= 6 << (3 * n++);
	}
	return res;
}

static int isStrongerOrEqual(const uint8_t a[5], const uint8_t b[5])
{
	int totalA = 0, totalB = 0;
	for(int i = 0; i < 5; i++)
	{
		totalA += a[i];
		totalB += b[i];
	}
	if(totalA != totalB)
		return totalA > totalB;
	for(int i = 4; i >= 0; i--)
		if(a[i] != b[i])
			return a[i] > b[i];
	return 1;
}

static int isAttacked(const RmobPosition* p, int square, int byBlack)
{
	uint64_t them = byBlack ? p->black : p->white, occupied = p->white | p->black, s = BB(square);
	uint64_t notA = 0xfefefefefefefefeull, notH = 0x7f7f7f7f7f7f7f7full;
	uint64_t pawns = byBlack ? ((s & notA) << 7) | ((s & notH) << 9) : ((s & notA) >> 9) | ((s & notH) >> 7);

	return ((pawns & p->pawns) | (knightAttacks(square) & p->knights) | (kingAttacks(square) & p->kings)
			| (bishopAttacks(square, occupied) & (p->bishops | p->queens)) | (rookAttacks(square, occupied) & (p->rooks | p->queens))) & them ? 1 : 0;
}

static int isValid(const RmobPosition* p)
{
	uint64_t all = p->white | p->black;

	if(!indexReady || p->castling || (p->white & p->black) || (popcount(all) > RMOB_MAX_PIECES))
		return 0;
	if((popcount(p->kings & p->white) != 1) || (popcount(p->kings & p->black) != 1) || (p->pawns & ~PAWN_REGION))
		return 0;
	if(((p->kings | p->queens | p->rooks | p->bishops | p->knights | p->pawns) != all)
			|| (popcount(p->kings) + popcount(p->queens) + popcount(p->rooks) + popcount(p->bishops) + popcount(p->knights) + popcount(p->pawns) != popcount(all)))
		return 0;

	/* The side which has just moved can't be in check */
	return !isAttacked(p, lsb(p->kings & (p->black_to_play ? p->white : p->black)), p->black_to_play ? 1 : 0);
}

/* Finds a valid position in the tables, regardless of en passant */

static const Table* locate(const RmobPosition* p, uint64_t* index)
{
	const uint64_t sides[2] = {p->white, p->black};
	const uint64_t kinds[6] = {p->kings, p->pawns, p->knights, p->bishops, p->rooks, p->queens};
	uint8_t material[2][5];

	for(int color = 0; color < 2; color++)
		for(int piece = 0; piece < 5; piece++)
			material[color][piece] = (uint8_t) popcount(kinds[piece + 1] & sides[color]);

	int us = p->black_to_play ? 1 : 0;
	int flip = memcmp(material[0], material[1], 5) ? !isStrongerOrEqual(material[0], material[1]) : us;

	Board b;
	b.us = us ^ flip;
	for(int piece = 0; piece < 6; piece++)
		for(int color = 0; color < 2; color++)
			b.pieces[piece][color] = kinds[piece] & sides[color ^ flip];

	if(flip)
	{
		uint8_t white[5];
		memcpy(white, material[0], 5);
		memcpy(material[0], material[1], 5);
		memcpy(material[1], white, 5);
		transform(&b, flipVertical);
	}

	const Table* t = tables[materialKey(material)];
	return t && positionIndex(t, &b, index) ? t : NULL;
}

/* 1 if (rmob1, dto1) is better than (rmob2, dto2): win fast, lose slowly */

/*
 * Outcomes for a side which has an accrual (negative if it has conceded it). With equal scores, the side which has to make progress,
 * for which the score is better than the accrual, prefers the shortest distance and the other one the longest.
 */

static int isBetter(int rmob1, int dto1, int rmob2, int dto2, int accrual)
{
	if(rmob1 != rmob2)
		return rmob1 > rmob2;
	if(rmob1 == accrual)
		return 0;
	return rmob1 > accrual ? dto1 < dto2 : dto1 > dto2;
}

static int isLegal(const RmobPosition* next) /* after a move */
{
	return !isAttacked(next, lsb(next->kings & (next->black_to_play ? next->white : next->black)), next->black_to_play ? 1 : 0);
}

/* What the side to play concedes with its number of legal moves, without en passant as in the tables. 0 if there is no other move */

static int ownMobility(const RmobPosition* p)
{
	int black = p->black_to_play ? 1 : 0, nMoves = 0;
	uint64_t us = black ? p->black : p->white, them = black ? p->white : p->black, occupied = us | them;

	for(uint64_t pieces = us; pieces; pieces &= pieces - 1)
	{
		int from = lsb(pieces);
		uint64_t targets = 0;

		if(BB(from) & p->pawns)
		{
			int forward = black ? -8 : 8, file = from & 7;

			if(!(occupied & BB(from + forward)))
			{
				targets |= BB(from + forward);
				if(((from >> 3) == (black ? 6 : 1)) && !(occupied & BB(from + 2 * forward)))
					targets |= BB(from + 2 * forward);
			}
			if(file > 0)
				targets |= BB(from + forward - 1) & them;
			if(file < 7)
				targets |= BB(from + forward + 1) & them;
		}
		else if(BB(from) & p->knights)
			targets = knightAttacks(from);
		else if(BB(from) & p->kings)
			targets = kingAttacks(from);
		else
		{
			if(BB(from) & (p->bishops | p->queens))
				targets |= bishopAttacks(from, occupied);
			if(BB(from) & (p->rooks | p->queens))
				targets |= rookAttacks(from, occupied);
		}

		for(targets &= ~us; targets; targets &= targets - 1)
		{
			uint64_t to = targets & (~targets + 1);
			RmobPosition next = *p;
			uint64_t* const pieceSets[8] = {&next.white, &next.black, &next.kings, &next.queens, &next.rooks, &next.bishops, &next.knights, &next.pawns};

			for(int i = 0; i < 8; i++)
			{
				int moving = (*pieceSets[i] & BB(from)) != 0;
				*pieceSets[i] &= ~(BB(from) | to);
				if(moving)
					*pieceSets[i] |= to;
			}
			next.black_to_play = !black;

			if(isLegal(&next))
				nMoves += ((BB(from) & p->pawns) && (to & 0xff000000000000ffull)) ? 4 : 1; /* promotions */
		}
	}

	if(!nMoves || (nMoves >= 64))
		return 0;
	return 127 - 2 * nMoves - (isAttacked(p, lsb(p->kings & us), !black) ? 0 : 1);
}

static int probeFresh(const RmobPosition* p, int* rmob, int* dto);

/*
 * The tables ignore en passant. Finds the best legal en passant capture, which is a reset: *found is 0 if there is none.
 * dto can be NULL. Returns 0 on failure.
 */

static int probeEnPassant(const RmobPosition* p, int* found, int* rmob, int* dto)
{
	int black = p->black_to_play ? 1 : 0, ep = p->ep_square;
	*found = 0;

	if((ep <= 0) || (ep >= 64) || ((ep >> 3) != (black ? 2 : 5)))
		return 1;

	int accrual = 0;
	uint64_t us = black ? p->black : p->white, them = black ? p->white : p->black;
	uint64_t captured = BB(black ? ep + 8 : ep - 8);

	if(!(captured & p->pawns & them) || ((p->white | p->black) & BB(ep)))
		return 1;

	for(int side = -1; side <= 1; side += 2)
	{
		int file = (ep & 7) + side;
		if((file < 0) || (file > 7))
			continue;

		uint64_t from = BB((black ? ep + 8 : ep - 8) + side);
		if(!(from & p->pawns & us))
			continue;

		RmobPosition next = *p;
		next.pawns = (p->pawns & ~(from | captured)) | BB(ep);
		next.white = black ? them & ~captured : (us & ~from) | BB(ep);
		next.black = black ? (us & ~from) | BB(ep) : them & ~captured;
		next.black_to_play = !black;
		next.ep_square = 0;

		if(isAttacked(&next, lsb(next.kings & (black ? next.black : next.white)), !black))
			continue;

		int score, distance = 0;
		if(!probeFresh(&next, &score, dto ? &distance : NULL))
			return 0;

		score = -score;
		if(score > 0)
			distance++;

		if(!*found && dto)
			accrual = -ownMobility(p);
		if(accrual && (score == accrual)) /* already conceded */
			distance = 0;

		if(!*found || isBetter(score, distance, *rmob, dto ? *dto : 0, accrual))
		{
			*found = 1;
			*rmob = score;
			if(dto)
				*dto = distance;
		}
	}

	return 1;
}

/* p is valid. dto can be NULL */

static int probeFresh(const RmobPosition* p, int* rmob, int* dto)
{
	int score, distance = 0, epFound, epScore = 0, epDistance = 0;
	uint64_t index;
	const Table* t = locate(p, &index);

	if(!t || !readRmob(t, index, &score) || (dto && !readDto(t, index, &distance)))
		return 0;
	if(!probeEnPassant(p, &epFound, &epScore, dto ? &epDistance : NULL))
		return 0;

	/*
	 * If en passant is the only legal move, the table sees a mate or a stalemate which is not there. -127 is always improved on. With other
	 * moves, -126 is a stalemate which can be forced later: a real value
	 */
	if(epFound && (((score == -126) && !ownMobility(p)) || isBetter(epScore, epDistance, score, distance, dto ? -ownMobility(p) : 0)))
	{
		score = epScore;
		distance = epDistance;
	}

	*rmob = score;
	if(dto)
		*dto = distance;
	return 1;
}

/* ------------------------------------------------- Interface ------------------------------------------------- */

RMOB_API int rmob_probe(const RmobPosition* position, int* rmob)
{
	return isValid(position) && probeFresh(position, rmob, NULL);
}

RMOB_API int rmob_probe_dto(const RmobPosition* position, int* rmob, int* dto)
{
	return isValid(position) && probeFresh(position, rmob, dto);
}

RMOB_API int rmob_probe_seasoned(const RmobPosition* position, int accrual, int* rmob, int* dto)
{
	if(!accrual)
		return isValid(position) && probeFresh(position, rmob, dto);
	if((accrual > RMOB_MAX_ACCRUAL) || (accrual < -RMOB_MAX_ACCRUAL) || !isValid(position))
		return 0;

	int epFound, epScore = 0, score = 0, distance = 0;
	uint64_t index;

	if(!probeEnPassant(position, &epFound, &epScore, NULL) || epFound) /* just after a reset, there can't be an accrual */
		return 0;

	const Table* t = locate(position, &index);
	if(!t || !readSeasoned(t, index, accrual, &score, dto ? &distance : NULL))
		return 0;

	*rmob = score;
	if(dto)
		*dto = distance;
	return 1;
}

static void closeTable(Table* t)
{
	for(int type = 0; type < TYPES; type++)
	{
		uint64_t nBlocks = t->kept[type] ? (t->size[0] + t->size[1] + t->blockSize[type] - 1) / t->blockSize[type] : 0;
		for(uint64_t i = 0; i < nBlocks; i++)
			if(t->kept[type][i])
				freeBlock(t->kept[type][i]);
		free(t->kept[type]);
		if(t->map[type] && !t->inMemory[type])
			munmap((void*) (uintptr_t) t->map[type], t->mapSize[type]);
	}
	free(t);
}

/* Checks the content of a file, and gives it to the table. Returns 1 if it is good */

static int useFile(Table* t, int type, const void* map, size_t size)
{
	FileHeader h;
	if(size < sizeof(FileHeader))
		return 0;
	memcpy(&h, map, sizeof(FileHeader));
	int goodBlocks = h.blockPositions && (h.blockPositions <= MAX_BLOCK_POSITIONS);
	uint64_t nBlocks = goodBlocks ? (t->size[0] + t->size[1] + h.blockPositions - 1) / h.blockPositions : 0;

	if((h.magic != FILE_MAGIC) || (h.version != versions[type]) || (h.type != (uint32_t) type) || !goodBlocks
			|| (h.size[0] != t->size[0]) || (h.size[1] != t->size[1]) || (h.nBlocks != nBlocks) || memcmp(h.material, t->material, sizeof(h.material))
			|| ((size - sizeof(FileHeader)) / sizeof(FileBlock) < nBlocks))
		return 0;

	if(!RMOB_CACHE_MB && (type != TYPE_RMOB) && !(t->kept[type] = (Block**) calloc(nBlocks, sizeof(Block*))))
		return 0;

	t->map[type] = (const uint8_t*) map;
	t->mapSize[type] = size;
	t->blockSize[type] = h.blockPositions;
	return 1;
}

static int openFile(Table* t, int type, const char* path)
{
	struct stat s;
	int fd = open(path, O_RDONLY);
	if(fd < 0)
		return 0;

	void* map = MAP_FAILED;
	if(!fstat(fd, &s) && ((size_t) s.st_size >= sizeof(FileHeader)))
		map = mmap(NULL, (size_t) s.st_size, PROT_READ, MAP_SHARED, fd, 0);
	close(fd);
	if(map == MAP_FAILED)
		return 0;

	if(!useFile(t, type, map, (size_t) s.st_size))
	{
		munmap(map, (size_t) s.st_size);
		return 0;
	}

	posix_madvise(map, (size_t) s.st_size, POSIX_MADV_RANDOM);
	return 1;
}

/* Looks for the files of a material in all the folders. Returns 1 if there is any */

static int openTable(const uint8_t material[2][5], const char* paths)
{
	static const char letters[6] = "PNBRQ";
	char name[16];
	int n = 0, any = 0;

	for(int color = 0; color < 2; color++)
	{
		if(color)
			name[n++] = 'v';
		name[n++] = 'K';
		for(int piece = 4; piece >= 0; piece--)
			for(int i = 0; i < material[color][piece]; i++)
				name[n++] = letters[piece];
	}
	name[n] = '\0';

	Table* t = (Table*) malloc(sizeof(Table));
	if(!t)
		return 0;
	initTable(t, material);

	for(const char* start = paths; start; )
	{
		const char* end = strchr(start, ':');
		int length = end ? (int) (end - start) : (int) strlen(start);

		if(length)
			for(int type = 0; type < TYPES; type++)
			{
				char path[4096];
				if(!t->map[type] && (snprintf(path, sizeof(path), "%.*s/%s.%s", length, start, name, extensions[type]) < (int) sizeof(path)))
					any |= openFile(t, type, path);
			}
		start = end ? end + 1 : NULL;
	}

	if(any)
		tables[materialKey(material)] = t;
	else
		closeTable(t);
	return any;
}

/* Enumerates the materials by adding pieces, from (color, piece) on */

static int openTables(uint8_t material[2][5], int color, int piece, int nPieces, const char* paths)
{
	int largest = 0;

	if(isStrongerOrEqual(material[0], material[1]) && openTable(material, paths))
		largest = nPieces;

	if(nPieces < RMOB_MAX_PIECES)
		for(int c = color; c < 2; c++)
			for(int i = c == color ? piece : 0; i < 5; i++)
			{
				material[c][i]++;
				int found = openTables(material, c, i, nPieces + 1, paths);
				material[c][i]--;
				if(found > largest)
					largest = found;
			}

	return largest;
}

RMOB_API int rmob_init(const char* paths)
{
	uint8_t material[2][5];

	rmob_free();
	if(!paths || !initIndex())
		return 0;

	memset(material, 0, sizeof(material));
	return openTables(material, 0, 0, 2, paths);
}

RMOB_API int rmob_add(const char* name, const void* data, size_t size)
{
	static const char letters[] = "PNBRQ";
	uint8_t material[2][5];
	int color = -1, nPieces = 0, type = 0;

	if(!initIndex())
		return 0;

	memset(material, 0, sizeof(material));
	for(; *name && (*name != '.'); name++)
	{
		if((*name == 'v') && (color == 0) && (name[1] == 'K'))
			continue;

		const char* letter = strchr(letters, *name);
		if((*name == 'K') && (color < 1))
			color++;
		else if(letter && (color >= 0))
			material[color][letter - letters]++;
		else
			return 0;
		if(++nPieces > RMOB_MAX_PIECES)
			return 0;
	}
	if((color != 1) || (*name != '.') || !isStrongerOrEqual(material[0], material[1]))
		return 0;
	while((type < TYPES) && strcmp(name + 1, extensions[type]))
		type++;
	if(type == TYPES)
		return 0;

	Table* t = tables[materialKey(material)];
	int isNew = !t;
	if(isNew)
	{
		t = (Table*) malloc(sizeof(Table));
		if(!t)
			return 0;
		initTable(t, material);
	}

	if(!t->map[type])
	{
		if(!useFile(t, type, data, size))
		{
			if(isNew)
				closeTable(t);
			return 0;
		}
		t->inMemory[type] = 1;
	}
	tables[materialKey(material)] = t;
	return nPieces;
}

RMOB_API void rmob_free(void)
{
	pthread_once(&shardsOnce, initShards);

	for(int i = 0; i < SHARDS; i++)
	{
		while(shards[i].newest)
		{
			Block* block = shards[i].newest;
			unlinkBlock(&shards[i], block);
			freeBlock(block);
		}
		shards[i].bytes = 0;
	}

	for(int i = 0; i < 32768; i++)
		if(tables[i])
		{
			closeTable(tables[i]);
			tables[i] = NULL;
		}
}
