// embed.h: files compiled into the binary, so it runs from anywhere on its own.
//
//   EMBED(VIEW_VS, "shaders/view.vs");   // in one .c file, outside any function
//   LoadShaderFromMemory((const char*)VIEW_VS, ...);
//
// The assembler copies the file in (.incbin), so there's nothing to generate. Paths are from
// where gcc runs: the repo's root (build.sh goes there). A 0 follows the data, so a text file
// is a C string; EMBED_SIZE doesn't count it.
#pragma once

#if defined(_WIN32)   // (only ELF's assembler has pushsection)
#define EMBED_SECTION     ".section .rdata,\"dr\"\n"
#define EMBED_SECTION_END ".text\n"
#else
#define EMBED_SECTION     ".pushsection .rodata\n"
#define EMBED_SECTION_END ".popsection\n"
#endif

#define EMBED(name, path) \
	__asm__(EMBED_SECTION \
	        ".balign 16\n" \
	        ".global " #name "\n" #name ":\n" \
	        ".incbin \"" path "\"\n" \
	        ".global " #name "_END\n" #name "_END:\n" \
	        ".byte 0\n" \
	        EMBED_SECTION_END); \
	extern const unsigned char name[], name##_END[]

#define EMBED_SIZE(name) ((int)(name##_END - name))
