#pragma once

// An arena allocator, after Ryan Fleury's "Untangling Lifetimes: The Arena
// Allocator" (https://www.rfleury.com/p/untangling-lifetimes-the-arena-allocator).
// The same allocator slop3d uses (slop3d/src/arena.h), as a standalone header.
//
// An arena is one big block of memory and one number: the position of the first free
// byte. Allocating ("pushing") moves the position forward. Freeing moves it back, and
// that frees everything pushed after that point at once. So instead of freeing each
// allocation, you put allocations that die together into the same arena, and free the
// whole group in one step.
//
//     Arena* arena = ArenaAlloc(1ull << 30, "level");     // reserve 1 GB of address space
//     Enemy* enemies = PushArrayZero(arena, Enemy, 100);  // allocate
//     char* name = PushStringF(arena, "level %d", 3);
//     ArenaClear(arena);                                  // free all of it
//
// Memory: ArenaAlloc reserves address space only, which costs (almost) nothing. Real
// memory is committed in chunks as the position moves past them. So an arena can grow to
// its full size without ever moving, and pointers into it stay valid.

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARENA_HEADER_SIZE   (64)          // the Arena struct lives at the start of its own memory
#define ARENA_COMMIT_CHUNK  (64 * 1024)   // commit at least this much at a time
#define ARENA_DEFAULT_ALIGN (16)
#define SCRATCH_ARENA_COUNT (2)
#define SCRATCH_ARENA_SIZE  (8ull << 30)  // reserved, not used: 8 GB of address space each

typedef struct Arena
{
	uint64_t pos;          // first free byte, counted from the arena's own address
	uint64_t committed;    // bytes backed by real memory
	uint64_t reserved;     // bytes of address space
	uint64_t peak;         // highest pos ever reached
	char name[16];
} Arena;

// A saved position: ArenaTempEnd frees everything pushed after it
typedef struct ArenaTemp
{
	Arena* arena;
	uint64_t pos;
} ArenaTemp;

// ---------------------------------------------------------------------------
// The operating system part: reserve address space, commit memory into it
// ---------------------------------------------------------------------------

#if defined(_WIN32)
__declspec(dllimport) void* __stdcall VirtualAlloc(void* address, size_t size, unsigned long type, unsigned long protect);
__declspec(dllimport) int __stdcall VirtualFree(void* address, size_t size, unsigned long type);
static inline void* OsReserve(uint64_t size) { return VirtualAlloc(NULL, size, 0x2000 /* MEM_RESERVE */, 0x01 /* PAGE_NOACCESS */); }
static inline bool OsCommit(void* p, uint64_t size) { return VirtualAlloc(p, size, 0x1000 /* MEM_COMMIT */, 0x04 /* PAGE_READWRITE */) != NULL; }
static inline void OsRelease(void* p, uint64_t size) { (void)size; VirtualFree(p, 0, 0x8000 /* MEM_RELEASE */); }
#else
#include <sys/mman.h>
// PROT_NONE: the addresses are ours, but touching them crashes until committed
static inline void* OsReserve(uint64_t size)
{
	void* p = mmap(NULL, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	return p == MAP_FAILED ? NULL : p;
}
static inline bool OsCommit(void* p, uint64_t size) { return mprotect(p, size, PROT_READ | PROT_WRITE) == 0; }
static inline void OsRelease(void* p, uint64_t size) { munmap(p, size); }
#endif

static inline uint64_t AlignUp(uint64_t x, uint64_t align) { return (x + align - 1) & ~(align - 1); }

static inline void ArenaFatal(const Arena* arena, const char* what)
{
	fprintf(stderr, "ARENA: %s (%s)\n", what, arena ? arena->name : "?");
	abort();
}

// ---------------------------------------------------------------------------
// Creating and destroying
// ---------------------------------------------------------------------------

static inline Arena* ArenaAlloc(uint64_t reserve, const char* name)
{
	reserve = AlignUp(reserve, ARENA_COMMIT_CHUNK);
	void* base = OsReserve(reserve);
	if (!base || !OsCommit(base, ARENA_COMMIT_CHUNK)) ArenaFatal(NULL, "can't reserve memory");
	Arena* arena = (Arena*)base;
	*arena = (Arena){ .pos = ARENA_HEADER_SIZE, .committed = ARENA_COMMIT_CHUNK, .reserved = reserve, .peak = ARENA_HEADER_SIZE };
	snprintf(arena->name, sizeof(arena->name), "%s", name);
	return arena;
}

static inline void ArenaRelease(Arena* arena) { OsRelease(arena, arena->reserved); }

// ---------------------------------------------------------------------------
// Push (allocate) and pop (free)
// ---------------------------------------------------------------------------

// Not cleared: memory freed and pushed again keeps its old contents (ArenaPushZero clears)
static inline void* ArenaPushAligned(Arena* arena, uint64_t size, uint64_t align)
{
	uint64_t start = AlignUp(arena->pos, align);
	uint64_t end = start + size;
	if (end > arena->reserved) ArenaFatal(arena, "out of reserved memory");
	if (end > arena->committed) // grow the committed part, a chunk at a time
	{
		uint64_t commit = AlignUp(end, ARENA_COMMIT_CHUNK);
		if (commit > arena->reserved) commit = arena->reserved;
		if (!OsCommit((uint8_t*)arena + arena->committed, commit - arena->committed)) ArenaFatal(arena, "can't commit memory");
		arena->committed = commit;
	}
	arena->pos = end;
	if (end > arena->peak) arena->peak = end;
	return (uint8_t*)arena + start;
}

static inline void* ArenaPush(Arena* arena, uint64_t size) { return ArenaPushAligned(arena, size, ARENA_DEFAULT_ALIGN); }

static inline void* ArenaPushZero(Arena* arena, uint64_t size)
{
	void* p = ArenaPush(arena, size);
	memset(p, 0, size);
	return p;
}

#define PushArray(arena, type, count)     ((type*)ArenaPush((arena), sizeof(type) * (count)))
#define PushArrayZero(arena, type, count) ((type*)ArenaPushZero((arena), sizeof(type) * (count)))
#define PushStruct(arena, type)           PushArray(arena, type, 1)
#define PushStructZero(arena, type)       PushArrayZero(arena, type, 1)

static inline uint64_t ArenaGetPos(const Arena* arena) { return arena->pos; }

// Frees everything pushed after `pos` (a value ArenaGetPos returned earlier)
static inline void ArenaSetPosBack(Arena* arena, uint64_t pos)
{
	if (pos < ARENA_HEADER_SIZE) pos = ARENA_HEADER_SIZE;
	if (pos < arena->pos) arena->pos = pos;
}

static inline void ArenaPop(Arena* arena, uint64_t size) { ArenaSetPosBack(arena, size < arena->pos ? arena->pos - size : 0); }
static inline void ArenaClear(Arena* arena) { ArenaSetPosBack(arena, 0); }
static inline uint64_t ArenaUsed(const Arena* arena) { return arena->pos - ARENA_HEADER_SIZE; }

// ---------------------------------------------------------------------------
// Temporary scopes and scratch arenas
// ---------------------------------------------------------------------------

static inline ArenaTemp ArenaTempBegin(Arena* arena) { return (ArenaTemp){ arena, arena->pos }; }
static inline void ArenaTempEnd(ArenaTemp temp) { ArenaSetPosBack(temp.arena, temp.pos); }

// Two scratch arenas per thread, made on first use
static _Thread_local Arena* t_scratch[SCRATCH_ARENA_COUNT];

// Temporary memory for the inside of a function. Push into scratch.arena, and
// ReleaseScratch frees all of it when you're done:
//
//     ArenaTemp scratch = GetScratch(NULL, 0);
//     int* work = PushArray(scratch.arena, int, 1000);
//     ...
//     ReleaseScratch(scratch);
//
// `conflicts`: arenas this function pushes RESULTS into (ones its caller keeps). If the
// caller got one of those from GetScratch too, using the same arena for the temporary
// work would put it on top of the results, and releasing it would free the results with
// it. GetScratch skips the conflicts. Two scratch arenas are enough for any call depth:
// there's always one that isn't the caller's. (examples/03_scratch.c shows the bug.)
static inline ArenaTemp GetScratch(Arena** conflicts, int conflictCount)
{
	for (int i = 0; i < SCRATCH_ARENA_COUNT; i++)
	{
		if (!t_scratch[i]) t_scratch[i] = ArenaAlloc(SCRATCH_ARENA_SIZE, i == 0 ? "scratch 0" : "scratch 1");
		bool taken = false;
		for (int j = 0; j < conflictCount && !taken; j++) taken = conflicts[j] == t_scratch[i];
		if (!taken) return ArenaTempBegin(t_scratch[i]);
	}
	ArenaFatal(NULL, "no free scratch arena");
	return (ArenaTemp){ 0 };
}

#define ReleaseScratch(temp) ArenaTempEnd(temp)

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------

// printf into an arena: the string lives as long as the arena's lifetime
static inline char* PushStringV(Arena* arena, const char* format, va_list args)
{
	va_list copy;
	va_copy(copy, args);
	int length = vsnprintf(NULL, 0, format, copy);
	va_end(copy);
	if (length < 0) length = 0;
	char* text = (char*)ArenaPushAligned(arena, (uint64_t)length + 1, 1);
	vsnprintf(text, (size_t)length + 1, format, args);
	return text;
}

static inline char* PushStringF(Arena* arena, const char* format, ...)
{
	va_list args;
	va_start(args, format);
	char* text = PushStringV(arena, format, args);
	va_end(args);
	return text;
}

// A copy of `length` bytes of `text`, zero terminated
static inline char* PushStringCopy(Arena* arena, const char* text, size_t length)
{
	char* copy = (char*)ArenaPushAligned(arena, length + 1, 1);
	memcpy(copy, text, length);
	copy[length] = 0;
	return copy;
}
