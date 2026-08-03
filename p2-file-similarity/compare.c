#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

/* word frequency distribution */

typedef struct wfd_node {
    char *word;
    int count;
    double freq;
    struct wfd_node *next;
} wfd_node;

typedef struct {
    wfd_node *head;
    int total_words;
} WFD;

/* insert a word into the sorted linked list (alphabetical order). */
static void wfd_insert(WFD *wfd, const char *word)
{
    wfd_node **curr = &wfd->head;
    while (*curr && strcmp((*curr)->word, word) < 0)
        curr = &(*curr)->next;

    if (*curr && strcmp((*curr)->word, word) == 0) {
        (*curr)->count++;
    } else {
        wfd_node *node = malloc(sizeof(wfd_node));
        if (!node) { 
            perror("malloc"); 
            exit(EXIT_FAILURE); 
        }
        node->word = strdup(word);
        if (!node->word) { 
            perror("strdup"); 
            exit(EXIT_FAILURE); 
        }
        node->count = 1;
        node->next = *curr;
        *curr = node;
    }
    wfd->total_words++;
}

/* convert counts to frequencies. */
static void wfd_compute_freq(WFD *wfd)
{
    if (wfd->total_words == 0) return;
    for (wfd_node *n = wfd->head; n; n = n->next)
        n->freq = (double)n->count / wfd->total_words;
}

static void wfd_free(WFD *wfd)
{
    wfd_node *n = wfd->head;
    while (n) {
        wfd_node *next = n->next;
        free(n->word);
        free(n);
        n = next;
    }
    free(wfd);
}

/* tokenizer / wfd builder */

static int is_word_char(unsigned char c)
{
    return isalpha(c) || isdigit(c) || c == '-';
}

static WFD *compute_wfd(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror(path);
        return NULL;
    }

    WFD *wfd = malloc(sizeof(WFD));
    if (!wfd) { 
        perror("malloc"); 
        exit(EXIT_FAILURE); 
    }
    wfd->head = NULL;
    wfd->total_words = 0;

    char buf[4096];
    char *word = NULL;
    int wlen = 0, wcap = 0;
    ssize_t n;

    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            unsigned char c = (unsigned char)buf[i];
            if (is_word_char(c)) {
                if (wlen >= wcap) {
                    wcap = wcap == 0 ? 64 : wcap * 2;
                    word = realloc(word, wcap);
                    if (!word) { 
                        perror("realloc"); 
                        exit(EXIT_FAILURE); 
                    }
                }
                word[wlen++] = tolower(c);
            } else if (isspace(c)) {
                if (wlen > 0) {
                    /* ensure room for null terminator */
                    if (wlen >= wcap) {
                        wcap = wlen + 1;
                        word = realloc(word, wcap);
                        if (!word) { 
                            perror("realloc"); 
                            exit(EXIT_FAILURE); 
                        }
                    }
                    word[wlen] = '\0';
                    wfd_insert(wfd, word);
                    wlen = 0;
                }
            }
            /* non-word, non-whitespace chars are silently ignored */
        }
    }
    if (n < 0) perror(path);

    /* flush last word if file doesn't end with whitespace */
    if (wlen > 0) {
        if (wlen >= wcap) {
            wcap = wlen + 1;
            word = realloc(word, wcap);
            if (!word) { 
                perror("realloc"); 
                exit(EXIT_FAILURE); 
            }
        }
        word[wlen] = '\0';
        wfd_insert(wfd, word);
    }

    free(word);
    close(fd);
    wfd_compute_freq(wfd);
    return wfd;
}

/* file set */

typedef struct {
    char *path;
    WFD  *wfd;
} FileEntry;

static FileEntry *g_files = NULL;
static int g_fcnt = 0;
static int g_fcap = 0;

static void add_file(const char *path)
{
    if (g_fcnt >= g_fcap) {
        g_fcap = g_fcap == 0 ? 16 : g_fcap * 2;
        g_files = realloc(g_files, g_fcap * sizeof(FileEntry));
        if (!g_files) { 
            perror("realloc"); 
            exit(EXIT_FAILURE); 
        }
    }
    g_files[g_fcnt].path = strdup(path);
    if (!g_files[g_fcnt].path) { 
        perror("strdup"); 
        exit(EXIT_FAILURE); 
    }
    g_files[g_fcnt].wfd = NULL;
    g_fcnt++;
}

/* directory traversal */

static const char *FILE_SUFFIX = ".txt";

static void traverse_dir(const char *path)
{
    DIR *dir = opendir(path);
    if (!dir) {
        perror(path);
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') 
            continue;

        /* build full path */
        size_t plen = strlen(path);
        size_t nlen = strlen(ent->d_name);
        char *full = malloc(plen + 1 + nlen + 1);
        if (!full) { 
            perror("malloc"); 
            exit(EXIT_FAILURE); 
        }
        memcpy(full, path, plen);
        full[plen] = '/';
        memcpy(full + plen + 1, ent->d_name, nlen + 1);

        struct stat st;
        if (stat(full, &st) < 0) {
            perror(full);
            free(full);
            continue;
        }

        if (S_ISDIR(st.st_mode)) {
            traverse_dir(full);
        } else if (S_ISREG(st.st_mode)) {
            size_t slen = strlen(FILE_SUFFIX);
            if (nlen >= slen && strcmp(ent->d_name + nlen - slen, FILE_SUFFIX) == 0) {
                add_file(full);
            }
        }
        free(full);
    }
    closedir(dir);
}

/* jensen-shannon distance */

static double compute_jsd(WFD *a, WFD *b)
{
    double kld_a = 0.0, kld_b = 0.0;
    wfd_node *na = a->head;
    wfd_node *nb = b->head;

    while (na || nb) {
        double fa, fb, mean;
        int cmp;

        if (na && nb)
            cmp = strcmp(na->word, nb->word);
        else if (na)
            cmp = -1;
        else
            cmp =  1;

        if (cmp == 0) {
            fa = na->freq;
            fb = nb->freq;
            na = na->next;
            nb = nb->next;
        } else if (cmp < 0) {
            fa = na->freq;  
            fb = 0.0;
            na = na->next;
        } else {
            fa = 0.0;
            fb = nb->freq;
            nb = nb->next;
        }

        mean = (fa + fb) / 2.0;

        if (fa > 0.0) 
            kld_a += fa * log2(fa / mean);
        if (fb > 0.0) 
            kld_b += fb * log2(fb / mean);
    }

    double val = (kld_a + kld_b) / 2.0;
    return val > 0.0 ? sqrt(val) : 0.0;
}

/* comparison result */

typedef struct {
    int i, j;
    double jsd;
    int combined;
} Comparison;

static int cmp_desc(const void *a, const void *b)
{
    const Comparison *ca = a;
    const Comparison *cb = b;
    if (cb->combined > ca->combined) 
        return  1;
    if (cb->combined < ca->combined) 
        return -1;
    return 0;
}

/* main */

int main(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <file|directory> ...\n", argv[0]);
        return EXIT_FAILURE;
    }

    int had_error = 0;

    /* collection phase */
    for (int i = 1; i < argc; i++) {
        struct stat st;
        if (stat(argv[i], &st) < 0) {
            perror(argv[i]);
            had_error = 1;
            continue;
        }
        if (S_ISDIR(st.st_mode))
            traverse_dir(argv[i]);
        else
            add_file(argv[i]);
    }

    if (g_fcnt < 2) {
        fprintf(stderr, "Error: fewer than 2 files to compare\n");
        for (int i = 0; i < g_fcnt; i++){
            free(g_files[i].path);
        }
        free(g_files);
        return EXIT_FAILURE;
    }

    for (int i = 0; i < g_fcnt; i++) {
        g_files[i].wfd = compute_wfd(g_files[i].path);
        if (!g_files[i].wfd) had_error = 1;
    }

    /* analysis phase */
    int npairs = g_fcnt * (g_fcnt - 1) / 2;
    Comparison *comps = malloc(npairs * sizeof(Comparison));
    if (!comps) { perror("malloc"); exit(EXIT_FAILURE); }

    int idx = 0;
    for (int i = 0; i < g_fcnt; i++) {
        for (int j = i + 1; j < g_fcnt; j++) {
            comps[idx].i = i;
            comps[idx].j = j;
            if (g_files[i].wfd && g_files[j].wfd) {
                comps[idx].jsd = compute_jsd(g_files[i].wfd, g_files[j].wfd);
                comps[idx].combined = g_files[i].wfd->total_words + g_files[j].wfd->total_words;
            } else {
                comps[idx].jsd = 0.0;
                comps[idx].combined = 0;
            }
            idx++;
        }
    }

    qsort(comps, npairs, sizeof(Comparison), cmp_desc);

    for (int k = 0; k < npairs; k++) {
        if (g_files[comps[k].i].wfd && g_files[comps[k].j].wfd) {
            printf("%.5f %s %s\n",
                   comps[k].jsd,
                   g_files[comps[k].i].path,
                   g_files[comps[k].j].path);
        }
    }

    /* cleanup */
    free(comps);
    for (int i = 0; i < g_fcnt; i++) {
        free(g_files[i].path);
        if (g_files[i].wfd) 
            wfd_free(g_files[i].wfd);
    }
    free(g_files);

    return had_error ? EXIT_FAILURE : EXIT_SUCCESS;
}
