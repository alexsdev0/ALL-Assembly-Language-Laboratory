#define _GNU_SOURCE
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#define ALL_MAX_PROGRAM_HEADERS 128
#define ALL_STACK_SIZE (8U * 1024U * 1024U)
#define ALL_MAX_ARG_ENV_BYTES (2U * 1024U * 1024U)

typedef struct
{
    uintptr_t address;
    size_t length;
} MappedSegment;

extern char **environ;

static int range_valid(uint64_t offset, uint64_t length, uint64_t total)
{
    return offset <= total && length <= total - offset;
}

static uint64_t align_down_u64(uint64_t value, uint64_t alignment)
{
    return value & ~(alignment - 1);
}

static uint64_t align_up_u64(uint64_t value, uint64_t alignment)
{
    if (value > UINT64_MAX - (alignment - 1))
        return UINT64_MAX;
    return (value + alignment - 1) & ~(alignment - 1);
}

static int copy_string_to_stack(uintptr_t *cursor, uintptr_t bottom,
                                const char *source, uintptr_t *result)
{
    size_t length = strlen(source) + 1;
    if (*cursor < bottom || length > *cursor - bottom)
        return 0;
    *cursor -= length;
    memcpy((void *)*cursor, source, length);
    *result = *cursor;
    return 1;
}

static int count_strings(char *const strings[], size_t *count, size_t *bytes)
{
    *count = 0;
    *bytes = 0;
    if (strings == NULL)
        return 1;
    while (strings[*count] != NULL)
    {
        size_t length = strlen(strings[*count]) + 1;
        if (length > ALL_MAX_ARG_ENV_BYTES - *bytes)
            return 0;
        *bytes += length;
        (*count)++;
        if (*count > 65536)
            return 0;
    }
    return 1;
}

static int build_initial_stack(void *stack_mapping, size_t stack_size,
                               int argc, char **argv,
                               uintptr_t entry, uintptr_t *stack_pointer)
{
    size_t program_argc = argc > 1 ? (size_t)(argc - 1) : 1;
    size_t env_count = 0;
    size_t env_bytes = 0;
    size_t arg_bytes = 0;

    char **program_argv = argv + 1;
    if (argc <= 1)
    {
        fprintf(stderr, "all-loader: manca il percorso del programma\n");
        return 0;
    }
    if (!count_strings(program_argv, &program_argc, &arg_bytes) ||
        !count_strings(environ, &env_count, &env_bytes) ||
        arg_bytes > ALL_MAX_ARG_ENV_BYTES - env_bytes || program_argc == 0)
    {
        fprintf(stderr, "all-loader: argomenti o ambiente troppo grandi o argv vuoto\n");
        return 0;
    }

    size_t aux_count = 10;
    size_t words = 1 + program_argc + 1 + env_count + 1 + aux_count * 2;
    if (words > SIZE_MAX / sizeof(uint64_t))
        return 0;
    size_t table_bytes = words * sizeof(uint64_t);

    uintptr_t bottom = (uintptr_t)stack_mapping;
    uintptr_t cursor = bottom + stack_size;
    uintptr_t *arg_pointers = calloc(program_argc == 0 ? 1 : program_argc, sizeof(uintptr_t));
    uintptr_t *env_pointers = calloc(env_count == 0 ? 1 : env_count, sizeof(uintptr_t));
    if (arg_pointers == NULL || env_pointers == NULL)
    {
        free(arg_pointers);
        free(env_pointers);
        return 0;
    }

    int success = 1;
    for (size_t i = program_argc; i > 0; i--)
    {
        if (!copy_string_to_stack(&cursor, bottom, program_argv[i - 1], &arg_pointers[i - 1]))
        {
            success = 0;
            break;
        }
    }
    for (size_t i = env_count; success && i > 0; i--)
    {
        if (!copy_string_to_stack(&cursor, bottom, environ[i - 1], &env_pointers[i - 1]))
        {
            success = 0;
            break;
        }
    }

    unsigned char random_bytes[16];
    if (success)
    {
        ssize_t got = getrandom(random_bytes, sizeof(random_bytes), 0);
        if (got != (ssize_t)sizeof(random_bytes))
        {
            int random_fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
            if (random_fd < 0 || read(random_fd, random_bytes, sizeof(random_bytes)) != (ssize_t)sizeof(random_bytes))
            {
                if (random_fd >= 0)
                    close(random_fd);
                success = 0;
            }
            else
            {
                close(random_fd);
            }
        }
    }

    uintptr_t random_address = 0;
    if (success && cursor >= bottom + sizeof(random_bytes))
    {
        cursor -= sizeof(random_bytes);
        memcpy((void *)cursor, random_bytes, sizeof(random_bytes));
        random_address = cursor;
    }
    else
    {
        success = 0;
    }

    if (!success || cursor < bottom + table_bytes + 32)
    {
        fprintf(stderr, "all-loader: stack iniziale insufficiente\n");
        free(arg_pointers);
        free(env_pointers);
        return 0;
    }

    cursor &= ~(uintptr_t)15;
    cursor -= table_bytes;
    cursor &= ~(uintptr_t)15;
    uint64_t *table = (uint64_t *)cursor;
    size_t index = 0;
    table[index++] = program_argc;
    for (size_t i = 0; i < program_argc; i++)
        table[index++] = arg_pointers[i];
    table[index++] = 0;
    for (size_t i = 0; i < env_count; i++)
        table[index++] = env_pointers[i];
    table[index++] = 0;

    const uint64_t auxv[][2] = {
        {AT_PAGESZ, (uint64_t)sysconf(_SC_PAGESIZE)},
        {AT_ENTRY, entry},
        {AT_UID, getuid()},
        {AT_EUID, geteuid()},
        {AT_GID, getgid()},
        {AT_EGID, getegid()},
        {AT_SECURE, 0},
        {AT_RANDOM, random_address},
        {AT_EXECFN, arg_pointers[0]},
        {AT_NULL, 0}
    };
    for (size_t i = 0; i < aux_count; i++)
    {
        table[index++] = auxv[i][0];
        table[index++] = auxv[i][1];
    }

    *stack_pointer = cursor;
    free(arg_pointers);
    free(env_pointers);
    return 1;
}

__attribute__((noreturn)) static void transfer_control(uintptr_t stack_pointer,
                                                         uintptr_t entry)
{
    __asm__ volatile(
        "mov %0, %%rsp\n\t"
        "xor %%rbp, %%rbp\n\t"
        "jmp *%1\n\t"
        :
        : "r"(stack_pointer), "r"(entry)
        : "memory");
    __builtin_unreachable();
}

static void print_usage(FILE *stream)
{
    fprintf(stream,
            "ALL-loader 1.0.0 - loader user-space ELF64 statico x86-64\n\n"
            "Uso: all-loader eseguibile [argomenti ...]\n\n"
            "Mappa i segmenti PT_LOAD di un ELF64 ET_EXEC statico e trasferisce\n"
            "il controllo al suo entry point con uno stack iniziale Linux-like.\n");
}

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)
    {
        print_usage(stdout);
        return argc < 2 ? 2 : 0;
    }
    if (strcmp(argv[1], "--version") == 0)
    {
        puts("ALL-loader 1.0.0");
        return 0;
    }

    const char *path = argv[1];
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
    {
        fprintf(stderr, "all-loader: impossibile aprire '%s': %s\n", path, strerror(errno));
        return 127;
    }

    struct stat status;
    if (fstat(fd, &status) != 0 || status.st_size < (off_t)sizeof(Elf64_Ehdr))
    {
        fprintf(stderr, "all-loader: file non valido\n");
        close(fd);
        return 126;
    }

    size_t file_size = (size_t)status.st_size;
    unsigned char *file_image = mmap(NULL, file_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (file_image == MAP_FAILED)
    {
        fprintf(stderr, "all-loader: mmap del file fallita: %s\n", strerror(errno));
        close(fd);
        return 126;
    }

    Elf64_Ehdr header;
    memcpy(&header, file_image, sizeof(header));
    if (memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
        header.e_ident[EI_CLASS] != ELFCLASS64 ||
        header.e_ident[EI_DATA] != ELFDATA2LSB ||
        header.e_ident[EI_VERSION] != EV_CURRENT ||
        header.e_type != ET_EXEC ||
        header.e_machine != EM_X86_64 ||
        header.e_version != EV_CURRENT ||
        header.e_ehsize != sizeof(Elf64_Ehdr) ||
        header.e_phentsize != sizeof(Elf64_Phdr) ||
        header.e_phnum == 0 || header.e_phnum > ALL_MAX_PROGRAM_HEADERS ||
        !range_valid(header.e_phoff,
                     (uint64_t)header.e_phnum * sizeof(Elf64_Phdr),
                     file_size))
    {
        fprintf(stderr, "all-loader: formato non supportato (richiesto ELF64 ET_EXEC x86-64)\n");
        munmap(file_image, file_size);
        close(fd);
        return 126;
    }

    size_t page_size = (size_t)sysconf(_SC_PAGESIZE);
    if (page_size == 0 || (page_size & (page_size - 1)) != 0)
    {
        fprintf(stderr, "all-loader: dimensione pagina non valida\n");
        munmap(file_image, file_size);
        close(fd);
        return 126;
    }

    Elf64_Phdr program_headers[ALL_MAX_PROGRAM_HEADERS];
    memcpy(program_headers, file_image + header.e_phoff,
           (size_t)header.e_phnum * sizeof(Elf64_Phdr));

    size_t load_count = 0;
    uintptr_t entry = (uintptr_t)header.e_entry;
    int entry_is_executable = 0;
    for (size_t i = 0; i < header.e_phnum; i++)
    {
        const Elf64_Phdr *ph = &program_headers[i];
        if (ph->p_type == PT_INTERP || ph->p_type == PT_DYNAMIC || ph->p_type == PT_TLS)
        {
            fprintf(stderr, "all-loader: ELF dinamici, interpreti e TLS non sono supportati\n");
            munmap(file_image, file_size);
            close(fd);
            return 126;
        }
        if (ph->p_type != PT_LOAD)
            continue;
        load_count++;

        if (ph->p_filesz == 0 || ph->p_filesz != ph->p_memsz ||
            !range_valid(ph->p_offset, ph->p_filesz, file_size) ||
            ph->p_vaddr < UINT64_C(0x10000) ||
            ph->p_vaddr > UINT64_C(0x00007ffffffff000) ||
            ph->p_memsz > UINT64_C(0x00007ffffffff000) - ph->p_vaddr ||
            (ph->p_flags & (PF_W | PF_X)) == (PF_W | PF_X) ||
            (ph->p_flags & ~(PF_R | PF_W | PF_X)) != 0 ||
            ph->p_align < page_size ||
            (ph->p_align & (ph->p_align - 1)) != 0 ||
            (ph->p_vaddr % page_size) != (ph->p_offset % page_size) ||
            (ph->p_vaddr % ph->p_align) != (ph->p_offset % ph->p_align))
        {
            fprintf(stderr, "all-loader: segmento PT_LOAD non valido o non supportato\n");
            munmap(file_image, file_size);
            close(fd);
            return 126;
        }

        uint64_t segment_end = ph->p_vaddr + ph->p_memsz;
        if ((ph->p_flags & PF_X) != 0 && entry >= ph->p_vaddr && entry < segment_end)
            entry_is_executable = 1;
    }

    if (load_count == 0 || !entry_is_executable)
    {
        fprintf(stderr, "all-loader: manca un segmento caricabile o entry point eseguibile\n");
        munmap(file_image, file_size);
        close(fd);
        return 126;
    }

    MappedSegment mapped[ALL_MAX_PROGRAM_HEADERS];
    size_t mapped_count = 0;
    int load_success = 1;
    for (size_t i = 0; i < header.e_phnum; i++)
    {
        const Elf64_Phdr *ph = &program_headers[i];
        if (ph->p_type != PT_LOAD)
            continue;

        uint64_t map_start = align_down_u64(ph->p_vaddr, page_size);
        uint64_t map_end = align_up_u64(ph->p_vaddr + ph->p_memsz, page_size);
        uint64_t file_offset = align_down_u64(ph->p_offset, page_size);
        if (map_end == UINT64_MAX || map_end <= map_start || map_end - map_start > SIZE_MAX)
        {
            load_success = 0;
            break;
        }

        int protection = 0;
        if ((ph->p_flags & PF_R) != 0) protection |= PROT_READ;
        if ((ph->p_flags & PF_W) != 0) protection |= PROT_WRITE;
        if ((ph->p_flags & PF_X) != 0) protection |= PROT_EXEC;

        void *mapping = mmap((void *)(uintptr_t)map_start,
                             (size_t)(map_end - map_start),
                             protection,
                             MAP_PRIVATE | MAP_FIXED_NOREPLACE,
                             fd,
                             (off_t)file_offset);
        if (mapping == MAP_FAILED || (uintptr_t)mapping != (uintptr_t)map_start)
        {
            if (mapping != MAP_FAILED)
                munmap(mapping, (size_t)(map_end - map_start));
            fprintf(stderr, "all-loader: impossibile mappare PT_LOAD a 0x%" PRIx64 ": %s\n",
                    map_start, mapping == MAP_FAILED ? strerror(errno) : "indirizzo non rispettato");
            load_success = 0;
            break;
        }
        mapped[mapped_count].address = (uintptr_t)mapping;
        mapped[mapped_count].length = (size_t)(map_end - map_start);
        mapped_count++;
    }

    munmap(file_image, file_size);
    close(fd);

    if (!load_success)
    {
        for (size_t i = 0; i < mapped_count; i++)
            munmap((void *)mapped[i].address, mapped[i].length);
        return 126;
    }

    void *stack = mmap(NULL, ALL_STACK_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (stack == MAP_FAILED)
    {
        fprintf(stderr, "all-loader: impossibile allocare lo stack: %s\n", strerror(errno));
        for (size_t i = 0; i < mapped_count; i++)
            munmap((void *)mapped[i].address, mapped[i].length);
        return 126;
    }

    uintptr_t new_stack = 0;
    if (!build_initial_stack(stack, ALL_STACK_SIZE, argc, argv, entry, &new_stack))
    {
        munmap(stack, ALL_STACK_SIZE);
        for (size_t i = 0; i < mapped_count; i++)
            munmap((void *)mapped[i].address, mapped[i].length);
        return 126;
    }

    transfer_control(new_stack, entry);
}
