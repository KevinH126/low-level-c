#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <signal.h>
#include <errno.h>

#define INIT_BUF   1024
#define INIT_TOKS  64
#define SEARCH_DIRS_COUNT 3

static const char *SEARCH_DIRS[SEARCH_DIRS_COUNT] = {
    "/usr/local/bin",
    "/usr/bin",
    "/bin"
};

typedef struct {
    char **data;
    size_t len;
    size_t cap;
} StrList;

static void sl_init(StrList *sl) {
    sl->cap = 8;
    sl->len = 0;
    sl->data = malloc(sl->cap * sizeof(char *));
}

static void sl_push(StrList *sl, char *s) {
    if (sl->len == sl->cap) {
        sl->cap *= 2;
        sl->data = realloc(sl->data, sl->cap * sizeof(char *));
    }
    sl->data[sl->len++] = s;
}

/* free array and all strings it holds */
static void sl_free_contents(StrList *sl) {
    for (size_t i = 0; i < sl->len; i++) free(sl->data[i]);
    free(sl->data);
    sl->data = NULL;
    sl->len = sl->cap = 0;
}

/* free the array only; strings are owned elsewhere */
static void sl_free_shell(StrList *sl) {
    free(sl->data);
    sl->data = NULL;
    sl->len = sl->cap = 0;
}

static char  g_rdbuf[4096];
static int   g_rdlen = 0;
static int   g_rdpos = 0;

/* read one line from fd using read(); returns malloc'd string or null on eof */
static char *readline_fd(int fd) {
    size_t cap = 256, len = 0;
    char *line = malloc(cap);
    if (!line) { perror("malloc"); exit(EXIT_FAILURE); }

    for (;;) {
        if (g_rdpos >= g_rdlen) {
            ssize_t n = read(fd, g_rdbuf, sizeof(g_rdbuf));
            if (n < 0) { perror("read"); free(line); return NULL; }
            if (n == 0) {
                if (len == 0) { free(line); return NULL; }
                line[len] = '\0';
                return line;
            }
            g_rdlen = (int)n;
            g_rdpos = 0;
        }
        char c = g_rdbuf[g_rdpos++];
        if (c == '\n') {
            line[len] = '\0';
            return line;
        }
        if (len + 1 >= cap) {
            cap *= 2;
            line = realloc(line, cap);
            if (!line) { perror("realloc"); exit(EXIT_FAILURE); }
        }
        line[len++] = c;
    }
}

/* split a command line into tokens; < > | are always separate; # starts a comment */
static StrList tokenize(const char *line) {
    StrList toks;
    sl_init(&toks);

    size_t i = 0, n = strlen(line);
    while (i < n) {
        while (i < n && (line[i] == ' ' || line[i] == '\t')) i++;
        if (i >= n) break;
        if (line[i] == '#') break;

        if (line[i] == '<' || line[i] == '>' || line[i] == '|') {
            char buf[2] = { line[i], '\0' };
            sl_push(&toks, strdup(buf));
            i++;
            continue;
        }

        size_t start = i;
        while (i < n && line[i] != ' ' && line[i] != '\t' &&
               line[i] != '<' && line[i] != '>' && line[i] != '|' &&
               line[i] != '#') {
            i++;
        }
        char *tok = malloc(i - start + 1);
        memcpy(tok, line + start, i - start);
        tok[i - start] = '\0';
        sl_push(&toks, tok);
    }
    return toks;
}

static int has_wildcard(const char *tok) {
    return strchr(tok, '*') != NULL;
}

/* check if name matches prefix*suffix; skips hidden files when prefix is empty */
static int match_pattern(const char *name, const char *prefix, size_t plen,
                         const char *suffix, size_t slen) {
    size_t nlen = strlen(name);
    if (plen == 0 && name[0] == '.') return 0;
    if (nlen < plen + slen) return 0;
    if (strncmp(name, prefix, plen) != 0) return 0;
    if (slen > 0 && strcmp(name + nlen - slen, suffix) != 0) return 0;
    return 1;
}

static int cmp_str(const void *a, const void *b) {
    return strcmp(*(const char **)a, *(const char **)b);
}

/* expand a wildcard token; appends sorted matches to out; returns match count */
static int expand_wildcard(const char *tok, StrList *out) {
    const char *last_slash = strrchr(tok, '/');
    char *dir_path = NULL;
    const char *pattern;

    if (last_slash) {
        size_t dlen = (size_t)(last_slash - tok);
        dir_path = malloc(dlen + 1);
        memcpy(dir_path, tok, dlen);
        dir_path[dlen] = '\0';
        pattern = last_slash + 1;
    } else {
        dir_path = strdup(".");
        pattern = tok;
    }

    const char *star = strchr(pattern, '*');
    if (!star) {
        free(dir_path);
        return 0;
    }
    size_t plen = (size_t)(star - pattern);
    const char *suffix = star + 1;
    size_t slen = strlen(suffix);

    DIR *dp = opendir(dir_path);
    if (!dp) {
        free(dir_path);
        return 0;
    }

    StrList matches;
    sl_init(&matches);

    struct dirent *ent;
    while ((ent = readdir(dp)) != NULL) {
        if (match_pattern(ent->d_name, pattern, plen, suffix, slen)) {
            char *full;
            if (last_slash) {
                size_t dlen = strlen(dir_path);
                size_t nlen = strlen(ent->d_name);
                full = malloc(dlen + 1 + nlen + 1);
                memcpy(full, dir_path, dlen);
                full[dlen] = '/';
                memcpy(full + dlen + 1, ent->d_name, nlen);
                full[dlen + 1 + nlen] = '\0';
            } else {
                full = strdup(ent->d_name);
            }
            sl_push(&matches, full);
        }
    }
    closedir(dp);
    free(dir_path);

    if (matches.len == 0) {
        sl_free_shell(&matches);
        return 0;
    }

    qsort(matches.data, matches.len, sizeof(char *), cmp_str);

    for (size_t i = 0; i < matches.len; i++) {
        sl_push(out, matches.data[i]);
    }
    int count = (int)matches.len;
    sl_free_shell(&matches);
    return count;
}

static int is_builtin(const char *name) {
    return (strcmp(name, "cd") == 0 || strcmp(name, "pwd") == 0 ||
            strcmp(name, "which") == 0 || strcmp(name, "exit") == 0);
}

/* search /usr/local/bin, /usr/bin, /bin for name; returns malloc'd path or null */
static char *resolve_program(const char *name) {
    for (int i = 0; i < SEARCH_DIRS_COUNT; i++) {
        size_t dlen = strlen(SEARCH_DIRS[i]);
        size_t nlen = strlen(name);
        char *path = malloc(dlen + 1 + nlen + 1);
        sprintf(path, "%s/%s", SEARCH_DIRS[i], name);
        if (access(path, X_OK) == 0) {
            return path;
        }
        free(path);
    }
    return NULL;
}

typedef struct {
    StrList args;
    char *infile;
    char *outfile;
} SubCmd;

/* parse token list into pipeline of subcmds; returns count or -1 on syntax error */
static int parse_tokens(StrList *toks, SubCmd **out_cmds) {
    int num_pipes = 0;
    for (size_t i = 0; i < toks->len; i++) {
        if (strcmp(toks->data[i], "|") == 0) num_pipes++;
    }
    int num_cmds = num_pipes + 1;
    SubCmd *cmds = calloc((size_t)num_cmds, sizeof(SubCmd));
    for (int i = 0; i < num_cmds; i++) {
        sl_init(&cmds[i].args);
        cmds[i].infile = NULL;
        cmds[i].outfile = NULL;
    }

    int cur = 0;
    size_t i = 0;
    while (i < toks->len) {
        char *t = toks->data[i];

        if (strcmp(t, "|") == 0) {
            if (cmds[cur].args.len == 0) goto syntax_error;
            cur++;
            i++;
            continue;
        }

        if (strcmp(t, "<") == 0) {
            i++;
            if (i >= toks->len || strcmp(toks->data[i], "<") == 0 ||
                strcmp(toks->data[i], ">") == 0 || strcmp(toks->data[i], "|") == 0) {
                goto syntax_error;
            }
            cmds[cur].infile = strdup(toks->data[i]);
            i++;
            continue;
        }

        if (strcmp(t, ">") == 0) {
            i++;
            if (i >= toks->len || strcmp(toks->data[i], "<") == 0 ||
                strcmp(toks->data[i], ">") == 0 || strcmp(toks->data[i], "|") == 0) {
                goto syntax_error;
            }
            cmds[cur].outfile = strdup(toks->data[i]);
            i++;
            continue;
        }

        if (has_wildcard(t)) {
            int matched = expand_wildcard(t, &cmds[cur].args);
            if (matched == 0)
                sl_push(&cmds[cur].args, strdup(t));
        } else {
            sl_push(&cmds[cur].args, strdup(t));
        }
        i++;
    }

    if (num_cmds > 0 && cmds[num_cmds - 1].args.len == 0 && num_pipes > 0) {
        goto syntax_error;
    }

    *out_cmds = cmds;
    return num_cmds;

syntax_error:
    for (int j = 0; j < num_cmds; j++) {
        sl_free_contents(&cmds[j].args);
        free(cmds[j].infile);
        free(cmds[j].outfile);
    }
    free(cmds);
    *out_cmds = NULL;
    return -1;
}

/* run a builtin command; returns 0 on success; sets *do_exit for exit */
static int exec_builtin(SubCmd *cmd, int *do_exit, int out_fd) {
    char *name = cmd->args.data[0];

    if (strcmp(name, "exit") == 0) {
        *do_exit = 1;
        return 0;
    }

    if (strcmp(name, "cd") == 0) {
        if (cmd->args.len > 2) {
            write(STDERR_FILENO, "cd: too many arguments\n", 23);
            return 1;
        }
        const char *target;
        if (cmd->args.len == 1) {
            target = getenv("HOME");
            if (!target) {
                write(STDERR_FILENO, "cd: HOME not set\n", 17);
                return 1;
            }
        } else {
            target = cmd->args.data[1];
        }
        if (chdir(target) != 0) {
            perror("cd");
            return 1;
        }
        return 0;
    }

    if (strcmp(name, "pwd") == 0) {
        char cwd[4096];
        if (getcwd(cwd, sizeof(cwd)) == NULL) {
            perror("pwd");
            return 1;
        }
        size_t len = strlen(cwd);
        write(out_fd, cwd, len);
        write(out_fd, "\n", 1);
        return 0;
    }

    if (strcmp(name, "which") == 0) {
        if (cmd->args.len != 2) return 1;
        const char *prog = cmd->args.data[1];
        if (is_builtin(prog)) return 1;
        char *path = resolve_program(prog);
        if (!path) return 1;
        write(out_fd, path, strlen(path));
        write(out_fd, "\n", 1);
        free(path);
        return 0;
    }

    return 1;
}

/* fork and exec an external command; returns child pid or -1 on error */
static pid_t run_external(SubCmd *cmd, int in_fd, int out_fd,
                          int default_stdin, int interactive) {
    (void)interactive;
    char *prog = cmd->args.data[0];
    char *path = NULL;

    if (strchr(prog, '/')) {
        path = strdup(prog);
        if (access(path, X_OK) != 0) {
            fprintf(stderr, "%s: %s\n", prog, strerror(errno));
            free(path);
            return -1;
        }
    } else {
        path = resolve_program(prog);
        if (!path) {
            fprintf(stderr, "%s: command not found\n", prog);
            return -1;
        }
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        free(path);
        return -1;
    }

    if (pid == 0) {
        if (cmd->infile) {
            int fd = open(cmd->infile, O_RDONLY);
            if (fd < 0) {
                perror(cmd->infile);
                _exit(EXIT_FAILURE);
            }
            dup2(fd, STDIN_FILENO);
            close(fd);
        } else if (in_fd >= 0) {
            dup2(in_fd, STDIN_FILENO);
        } else {
            if (default_stdin != STDIN_FILENO)
                dup2(default_stdin, STDIN_FILENO);
        }

        if (cmd->outfile) {
            int fd = open(cmd->outfile, O_WRONLY | O_CREAT | O_TRUNC, 0640);
            if (fd < 0) {
                perror(cmd->outfile);
                _exit(EXIT_FAILURE);
            }
            dup2(fd, STDOUT_FILENO);
            close(fd);
        } else if (out_fd >= 0) {
            dup2(out_fd, STDOUT_FILENO);
        }

        char **argv = malloc((cmd->args.len + 1) * sizeof(char *));
        for (size_t i = 0; i < cmd->args.len; i++)
            argv[i] = cmd->args.data[i];
        argv[cmd->args.len] = NULL;

        execv(path, argv);
        perror(prog);
        _exit(EXIT_FAILURE);
    }

    free(path);
    return pid;
}

/* execute a full pipeline; returns 0 on success; sets *do_exit if exit was invoked */
static int exec_pipeline(SubCmd *cmds, int num_cmds, int interactive,
                         int *wait_status, int *do_exit) {
    int devnull_fd = -1;
    int default_stdin = STDIN_FILENO;

    if (!interactive) {
        devnull_fd = open("/dev/null", O_RDONLY);
        if (devnull_fd < 0) {
            perror("/dev/null");
            return -1;
        }
        default_stdin = devnull_fd;
    }

    pid_t *pids = calloc((size_t)num_cmds, sizeof(pid_t));
    int prev_read_fd = -1;
    int result = 0;

    for (int i = 0; i < num_cmds; i++) {
        if (num_cmds == 1 && is_builtin(cmds[i].args.data[0])) {
            int builtin_out_fd = STDOUT_FILENO;
            int opened_fd = -1;
            if (cmds[i].outfile) {
                opened_fd = open(cmds[i].outfile, O_WRONLY | O_CREAT | O_TRUNC, 0640);
                if (opened_fd < 0) {
                    perror(cmds[i].outfile);
                    result = 1;
                    goto cleanup;
                }
                builtin_out_fd = opened_fd;
            }
            result = exec_builtin(&cmds[i], do_exit, builtin_out_fd);
            if (opened_fd >= 0) close(opened_fd);
            *wait_status = 0;
            goto cleanup;
        }

        if (is_builtin(cmds[i].args.data[0])) {
            int pipefd[2] = {-1, -1};
            if (i < num_cmds - 1) {
                if (pipe(pipefd) < 0) {
                    perror("pipe");
                    result = -1;
                    goto cleanup_pids;
                }
            }

            pid_t pid = fork();
            if (pid < 0) {
                perror("fork");
                if (pipefd[0] >= 0) { close(pipefd[0]); close(pipefd[1]); }
                result = -1;
                goto cleanup_pids;
            }
            if (pid == 0) {
                if (prev_read_fd >= 0) {
                    dup2(prev_read_fd, STDIN_FILENO);
                    close(prev_read_fd);
                }
                if (pipefd[1] >= 0) {
                    dup2(pipefd[1], STDOUT_FILENO);
                    close(pipefd[1]);
                }
                if (pipefd[0] >= 0) close(pipefd[0]);

                int out_fd_builtin = STDOUT_FILENO;
                if (cmds[i].outfile) {
                    int fd = open(cmds[i].outfile, O_WRONLY | O_CREAT | O_TRUNC, 0640);
                    if (fd < 0) { perror(cmds[i].outfile); _exit(EXIT_FAILURE); }
                    dup2(fd, STDOUT_FILENO);
                    close(fd);
                    out_fd_builtin = STDOUT_FILENO;
                }

                int dummy_exit = 0;
                int r = exec_builtin(&cmds[i], &dummy_exit, out_fd_builtin);
                _exit(r == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
            }
            pids[i] = pid;

            if (strcmp(cmds[i].args.data[0], "exit") == 0)
                *do_exit = 1;

            if (prev_read_fd >= 0) close(prev_read_fd);
            if (pipefd[1] >= 0) close(pipefd[1]);
            prev_read_fd = pipefd[0];
            continue;
        }

        int pipefd[2] = {-1, -1};
        if (i < num_cmds - 1) {
            if (pipe(pipefd) < 0) {
                perror("pipe");
                result = -1;
                goto cleanup_pids;
            }
        }

        int in_fd = prev_read_fd;
        int out_fd = (i < num_cmds - 1) ? pipefd[1] : -1;

        pid_t pid = run_external(&cmds[i], in_fd, out_fd, default_stdin, interactive);

        if (prev_read_fd >= 0) close(prev_read_fd);
        if (pipefd[1] >= 0) close(pipefd[1]);
        prev_read_fd = pipefd[0];

        if (pid < 0) {
            pids[i] = -1;
            result = -1;
        } else {
            pids[i] = pid;
        }
    }

cleanup_pids:
    if (prev_read_fd >= 0) close(prev_read_fd);

    *wait_status = 0;
    for (int i = 0; i < num_cmds; i++) {
        if (pids[i] > 0) {
            int st;
            waitpid(pids[i], &st, 0);
            if (i == num_cmds - 1) {
                *wait_status = st;
                if (WIFEXITED(st) && WEXITSTATUS(st) == 0)
                    result = 0;
                else
                    result = 1;
            }
        }
    }

cleanup:
    free(pids);
    if (devnull_fd >= 0) close(devnull_fd);
    return result;
}

/* print the shell prompt with ~ substitution for home directory */
static void print_prompt(void) {
    char cwd[4096];
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        write(STDOUT_FILENO, "?$ ", 3);
        return;
    }
    const char *home = getenv("HOME");
    if (home && strncmp(cwd, home, strlen(home)) == 0) {
        size_t hlen = strlen(home);
        if (cwd[hlen] == '\0') {
            write(STDOUT_FILENO, "~$ ", 3);
        } else if (cwd[hlen] == '/') {
            write(STDOUT_FILENO, "~", 1);
            write(STDOUT_FILENO, cwd + hlen, strlen(cwd + hlen));
            write(STDOUT_FILENO, "$ ", 2);
        } else {
            write(STDOUT_FILENO, cwd, strlen(cwd));
            write(STDOUT_FILENO, "$ ", 2);
        }
    } else {
        write(STDOUT_FILENO, cwd, strlen(cwd));
        write(STDOUT_FILENO, "$ ", 2);
    }
}

int main(int argc, char *argv[]) {
    int fd;
    int interactive = 0;

    if (argc > 2) {
        fprintf(stderr, "Usage: mysh [script]\n");
        return EXIT_FAILURE;
    }

    if (argc == 2) {
        fd = open(argv[1], O_RDONLY);
        if (fd < 0) {
            perror(argv[1]);
            return EXIT_FAILURE;
        }
        interactive = 0;
    } else {
        fd = STDIN_FILENO;
        interactive = isatty(STDIN_FILENO);
    }

    if (interactive) {
        const char *welcome = "Welcome to my shell!\n";
        write(STDOUT_FILENO, welcome, strlen(welcome));
    }

    int last_status = 0;
    int last_wait_status = 0;
    int had_cmd = 0;

    for (;;) {
        if (interactive) {
            if (had_cmd && last_status != 0) {
                if (WIFSIGNALED(last_wait_status)) {
                    char sigbuf[256];
                    snprintf(sigbuf, sizeof(sigbuf), "Terminated by signal %d: %s\n",
                             WTERMSIG(last_wait_status),
                             strsignal(WTERMSIG(last_wait_status)));
                    write(STDERR_FILENO, sigbuf, strlen(sigbuf));
                } else if (WIFEXITED(last_wait_status) && WEXITSTATUS(last_wait_status) != 0) {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "Exited with status %d\n",
                             WEXITSTATUS(last_wait_status));
                    write(STDERR_FILENO, buf, strlen(buf));
                }
            }
            print_prompt();
        }

        char *line = readline_fd(fd);
        if (line == NULL)
            break;

        StrList toks = tokenize(line);
        free(line);

        if (toks.len == 0) {
            sl_free_contents(&toks);
            had_cmd = 0;
            continue;
        }

        SubCmd *cmds = NULL;
        int num_cmds = parse_tokens(&toks, &cmds);
        sl_free_contents(&toks);

        if (num_cmds < 0) {
            fprintf(stderr, "syntax error\n");
            last_wait_status = 0;
            last_status = 1;
            had_cmd = 1;
            continue;
        }

        if (num_cmds == 0 || (num_cmds == 1 && cmds[0].args.len == 0)) {
            for (int i = 0; i < num_cmds; i++) {
                sl_free_contents(&cmds[i].args);
                free(cmds[i].infile);
                free(cmds[i].outfile);
            }
            free(cmds);
            had_cmd = 0;
            continue;
        }

        int do_exit = 0;
        int wait_status = 0;
        int res = exec_pipeline(cmds, num_cmds, interactive, &wait_status, &do_exit);

        last_status = (res == 0) ? 0 : 1;
        last_wait_status = wait_status;
        had_cmd = 1;

        if (num_cmds == 1 && is_builtin(cmds[0].args.data[0]) && res != 0)
            last_wait_status = 1 << 8;

        for (int i = 0; i < num_cmds; i++) {
            sl_free_contents(&cmds[i].args);
            free(cmds[i].infile);
            free(cmds[i].outfile);
        }
        free(cmds);

        if (do_exit) break;
    }

    if (interactive) {
        const char *bye = "mysh: exiting\n";
        write(STDOUT_FILENO, bye, strlen(bye));
    }

    if (fd != STDIN_FILENO) close(fd);
    return EXIT_SUCCESS;
}
