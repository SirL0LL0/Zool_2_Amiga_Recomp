/* dis68k: disassemble a memory image with Musashi's disassembler.
 *
 *     dis68k <image> <base> <from> <to> [68000|68020]
 *
 * <image> is loaded at address <base>; addresses are hexadecimal (with or without $ / 0x).
 * One line per instruction: address, words, text.  Built by CMake (target dis68k). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"

static unsigned char *img;
static unsigned long img_base, img_size;

static unsigned int rd8(unsigned int a)
{
    a -= img_base;
    return a < img_size ? img[a] : 0;
}
unsigned int m68k_read_disassembler_8(unsigned int a) { return rd8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return rd8(a) << 8 | rd8(a + 1); }
unsigned int m68k_read_disassembler_32(unsigned int a)
{
    return m68k_read_disassembler_16(a) << 16 | m68k_read_disassembler_16(a + 2);
}
/* the disassembler links against the core's memory callbacks: never called here */
unsigned int m68k_read_memory_8(unsigned int a) { return rd8(a); }
unsigned int m68k_read_memory_16(unsigned int a) { return m68k_read_disassembler_16(a); }
unsigned int m68k_read_memory_32(unsigned int a) { return m68k_read_disassembler_32(a); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { (void)a; (void)v; }
void m68k_write_memory_16(unsigned int a, unsigned int v) { (void)a; (void)v; }
void m68k_write_memory_32(unsigned int a, unsigned int v) { (void)a; (void)v; }

static unsigned long hex(const char *s)
{
    if (*s == '$') s++;
    return strtoul(s, NULL, 16);
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "dis68k <image> <base> <from> <to> [68000|68020]\n");
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    img_size = (unsigned long)ftell(f);
    fseek(f, 0, SEEK_SET);
    img = malloc(img_size);
    if (fread(img, 1, img_size, f) != img_size) { fclose(f); return 1; }
    fclose(f);
    img_base = hex(argv[2]);
    unsigned long a = hex(argv[3]), fine = hex(argv[4]);
    unsigned int cpu = (argc > 5 && strstr(argv[5], "20")) ? M68K_CPU_TYPE_68020 : M68K_CPU_TYPE_68000;
    char buf[256];
    while (a < fine) {
        unsigned int n = m68k_disassemble(buf, (unsigned int)a, cpu);
        if (n == 0) n = 2;
        printf("%06lX ", a);
        for (unsigned int i = 0; i < 10; i += 2)
            if (i < n) printf("%04X", m68k_read_disassembler_16((unsigned int)(a + i)));
            else printf("    ");
        printf(" %s\n", buf);
        a += n;
    }
    return 0;
}
