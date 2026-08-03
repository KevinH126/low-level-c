#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>

#define MAX_CLIENTS 128
#define NAME_MAX_LEN 32
#define STATUS_MAX_LEN 64
#define MSG_MAX_LEN 80
#define BUF_SIZE 65536

/* per-client state */
typedef struct {
    int fd;
    int named;           /* 1 if this client has chosen a screen name */
    char name[NAME_MAX_LEN + 1];
    char status[STATUS_MAX_LEN + 1];
    char rbuf[BUF_SIZE]; /* read buffer */
    int rlen;            /* bytes buffered */
} client_t;

static client_t clients[MAX_CLIENTS];
static struct pollfd pfds[MAX_CLIENTS + 1]; /* +1 for listen fd */
static int nclients = 0;

/* check if a character is valid for screen names */
static int valid_name_char(char c) {
    return isalpha((unsigned char)c) || isdigit((unsigned char)c)
        || c == '-' || c == '_';
}

/* check if a character is valid for status/message (range 32-126) */
static int valid_msg_char(char c) {
    unsigned char uc = (unsigned char)c;
    return uc >= 32 && uc <= 126;
}

/* send exactly len bytes; returns 0 on success, -1 on error */
static int send_all(int fd, const char *buf, int len) {
    int sent = 0;
    while (sent < len) {
        int n = write(fd, buf + sent, len - sent);
        if (n <= 0) return -1;
        sent += n;
    }
    return 0;
}

/* send a MSG message: 1|MSG|<len>|<from>|<to>|<body>| */
static void send_msg(int fd, const char *from, const char *to, const char *body) {
    /* body may contain newlines but all chars must be valid */
    int body_len = strlen(body);
    int from_len = strlen(from);
    int to_len = strlen(to);
    /* payload: from|to|body| */
    int payload_len = from_len + 1 + to_len + 1 + body_len + 1;
    char buf[BUF_SIZE];
    int total = snprintf(buf, sizeof(buf), "1|MSG|%d|%s|%s|%s|",
                         payload_len, from, to, body);
    send_all(fd, buf, total);
}

/* send an ERR message: 1|ERR|<len>|<code>|<explanation>| */
static void send_err(int fd, int code, const char *explanation) {
    char buf[512];
    int explen = strlen(explanation);
    /* payload: code_char|explanation| */
    /* code is a single digit, so payload len = 1 + 1 + explen + 1 */
    int payload_len = 2 + explen + 1;
    int total = snprintf(buf, sizeof(buf), "1|ERR|%d|%d|%s|",
                         payload_len, code, explanation);
    send_all(fd, buf, total);
}

/* look up a client index by name, returns -1 if not found */
static int find_client(const char *name) {
    for (int i = 0; i < nclients; i++) {
        if (clients[i].named && strcmp(clients[i].name, name) == 0)
            return i;
    }
    return -1;
}

/* broadcast a MSG to all named clients */
static void broadcast(const char *from, const char *to, const char *body) {
    for (int i = 0; i < nclients; i++) {
        if (clients[i].named)
            send_msg(clients[i].fd, from, to, body);
    }
}

/* remove client at index i, shift remaining clients down */
static void remove_client(int i) {
    close(clients[i].fd);
    /* shift clients */
    for (int j = i; j < nclients - 1; j++) {
        clients[j] = clients[j + 1];
    }
    nclients--;
}

/* process one complete message from client i.
   message is null-terminated string of the raw message (header + body).
   returns 0 normally, -1 if the client should be disconnected. */
static int process_message(int i, char *msg) {
    /* parse header: 1|XXX|ddddd| */
    int version;
    char code[4];
    int bodylen;
    int header_consumed;

    int ret = sscanf(msg, "%d|%3[^|]|%d|%n", &version, code, &bodylen, &header_consumed);
    if (ret < 3) {
        send_err(clients[i].fd, 0, "malformed message");
        return -1;
    }
    if (version != 1) {
        send_err(clients[i].fd, 0, "unknown protocol version");
        return -1;
    }

    char *body = msg + header_consumed;
    /* body should be bodylen bytes; last byte should be '|' */
    if (bodylen < 1 || body[bodylen - 1] != '|') {
        send_err(clients[i].fd, 0, "body does not end with |");
        return -1;
    }
    /* null-terminate body for easier field parsing */
    body[bodylen] = '\0'; /* safe: we allocated extra space */

    if (strcmp(code, "NAM") == 0) {
        /* body: <name>| */
        /* strip trailing | */
        char namebuf[NAME_MAX_LEN + 2];
        strncpy(namebuf, body, bodylen);
        namebuf[bodylen] = '\0';
        /* remove trailing | */
        int nl = strlen(namebuf);
        if (nl > 0 && namebuf[nl - 1] == '|') namebuf[nl - 1] = '\0';

        /* validate length */
        int namelen = strlen(namebuf);
        if (namelen == 0 || namelen > NAME_MAX_LEN) {
            send_err(clients[i].fd, 4, "name too long or empty");
            return 0;
        }
        /* validate chars */
        for (int k = 0; k < namelen; k++) {
            if (!valid_name_char(namebuf[k])) {
                send_err(clients[i].fd, 3, "illegal character in name");
                return 0;
            }
        }
        /* check for reserved name #all */
        if (strcmp(namebuf, "#all") == 0) {
            send_err(clients[i].fd, 3, "illegal character in name");
            return 0;
        }
        /* check uniqueness */
        if (find_client(namebuf) >= 0) {
            send_err(clients[i].fd, 1, "name in use");
            return 0;
        }
        /* accept */
        strncpy(clients[i].name, namebuf, NAME_MAX_LEN);
        clients[i].name[NAME_MAX_LEN] = '\0';
        clients[i].status[0] = '\0';
        clients[i].named = 1;
        send_msg(clients[i].fd, "#all", clients[i].name, "Welcome to the chat!");
        return 0;

    } else if (strcmp(code, "SET") == 0) {
        if (!clients[i].named) {
            send_err(clients[i].fd, 0, "must set name first");
            return -1;
        }
        /* body: <status>| */
        char statusbuf[STATUS_MAX_LEN + 2];
        strncpy(statusbuf, body, bodylen);
        statusbuf[bodylen] = '\0';
        int sl = strlen(statusbuf);
        if (sl > 0 && statusbuf[sl - 1] == '|') statusbuf[sl - 1] = '\0';

        int statuslen = strlen(statusbuf);
        if (statuslen > STATUS_MAX_LEN) {
            send_err(clients[i].fd, 4, "status too long");
            return 0;
        }
        for (int k = 0; k < statuslen; k++) {
            if (!valid_msg_char(statusbuf[k])) {
                send_err(clients[i].fd, 3, "illegal character in status");
                return 0;
            }
        }
        strncpy(clients[i].status, statusbuf, STATUS_MAX_LEN);
        clients[i].status[STATUS_MAX_LEN] = '\0';
        if (statuslen > 0) {
            char announcement[128 + STATUS_MAX_LEN];
            snprintf(announcement, sizeof(announcement),
                     "%s is now \"%s\"", clients[i].name, clients[i].status);
            broadcast("#all", "#all", announcement);
        }
        return 0;

    } else if (strcmp(code, "MSG") == 0) {
        if (!clients[i].named) {
            send_err(clients[i].fd, 0, "must set name first");
            return -1;
        }
        /* body: <sender_ignored>|<recipient>|<message>| */
        /* parse fields separated by | */
        /* find first | (end of sender) */
        char *p = body;
        char *sender_end = strchr(p, '|');
        if (!sender_end) { send_err(clients[i].fd, 0, "malformed MSG"); return -1; }
        /* skip sender field (we ignore it) */
        p = sender_end + 1;
        char *recip_end = strchr(p, '|');
        if (!recip_end) { send_err(clients[i].fd, 0, "malformed MSG"); return -1; }
        int recip_len = recip_end - p;
        char recipient[NAME_MAX_LEN + 5];
        if (recip_len >= (int)sizeof(recipient)) {
            send_err(clients[i].fd, 4, "recipient too long");
            return 0;
        }
        strncpy(recipient, p, recip_len);
        recipient[recip_len] = '\0';

        p = recip_end + 1;
        /* message body: everything up to the last | */
        /* body ends with | at body[bodylen-1] which we zeroed; but we copied body up to bodylen */
        /* p now points to message; it ends before the trailing | we zeroed */
        /* the trailing | was at body+bodylen-1, we set body[bodylen]=0 above */
        /* so from p to end of string (body+bodylen-1) exclusive is the message */
        int msgbody_len = (body + bodylen - 1) - p;
        if (msgbody_len < 1) {
            send_err(clients[i].fd, 0, "empty message");
            return 0;
        }
        if (msgbody_len > MSG_MAX_LEN) {
            send_err(clients[i].fd, 4, "message too long");
            return 0;
        }
        char msgbody[MSG_MAX_LEN + 1];
        strncpy(msgbody, p, msgbody_len);
        msgbody[msgbody_len] = '\0';

        for (int k = 0; k < msgbody_len; k++) {
            if (!valid_msg_char(msgbody[k])) {
                send_err(clients[i].fd, 3, "illegal character in message");
                return 0;
            }
        }

        if (strcmp(recipient, "#all") == 0) {
            broadcast(clients[i].name, "#all", msgbody);
        } else {
            int j = find_client(recipient);
            if (j < 0) {
                send_err(clients[i].fd, 2, "unknown recipient");
                return 0;
            }
            send_msg(clients[j].fd, clients[i].name, recipient, msgbody);
        }
        return 0;

    } else if (strcmp(code, "WHO") == 0) {
        if (!clients[i].named) {
            send_err(clients[i].fd, 0, "must set name first");
            return -1;
        }
        /* body: <name_or_room>| */
        char whobuf[NAME_MAX_LEN + 5];
        strncpy(whobuf, body, bodylen);
        whobuf[bodylen] = '\0';
        int wl = strlen(whobuf);
        if (wl > 0 && whobuf[wl - 1] == '|') whobuf[wl - 1] = '\0';

        if (strcmp(whobuf, "#all") == 0) {
            /* build response: name: status\nname\n... */
            char response[BUF_SIZE];
            int pos = 0;
            for (int j = 0; j < nclients; j++) {
                if (!clients[j].named) continue;
                if (pos > 0) {
                    response[pos++] = '\n';
                }
                if (clients[j].status[0] != '\0') {
                    pos += snprintf(response + pos, sizeof(response) - pos,
                                   "%s: %s", clients[j].name, clients[j].status);
                } else {
                    pos += snprintf(response + pos, sizeof(response) - pos,
                                   "%s", clients[j].name);
                }
            }
            response[pos] = '\0';
            send_msg(clients[i].fd, "#all", clients[i].name, response);
        } else {
            int j = find_client(whobuf);
            if (j < 0) {
                send_err(clients[i].fd, 2, "unknown user");
                return 0;
            }
            char response[NAME_MAX_LEN + 2 + STATUS_MAX_LEN + 1];
            if (clients[j].status[0] != '\0') {
                snprintf(response, sizeof(response), "%s: %s",
                         clients[j].name, clients[j].status);
            } else {
                snprintf(response, sizeof(response), "No status");
            }
            send_msg(clients[i].fd, "#all", clients[i].name, response);
        }
        return 0;

    } else {
        send_err(clients[i].fd, 0, "unknown message type");
        return -1;
    }
}

/* read and process data from client i.
   returns 0 normally, -1 if client should be removed. */
static int handle_client(int i) {
    int fd = clients[i].fd;
    int space = BUF_SIZE - clients[i].rlen - 1;
    if (space <= 0) {
        /* buffer full without a complete message - fatal */
        send_err(fd, 0, "message too large");
        return -1;
    }
    int n = read(fd, clients[i].rbuf + clients[i].rlen, space);
    if (n <= 0) {
        return -1; /* disconnect */
    }
    clients[i].rlen += n;
    clients[i].rbuf[clients[i].rlen] = '\0';

    /* process all complete messages in buffer */
    while (1) {
        /* parse header to find total message length */
        char *buf = clients[i].rbuf;
        int version;
        char code[4];
        int bodylen;
        int header_consumed;
        int ret = sscanf(buf, "%d|%3[^|]|%d|%n", &version, code, &bodylen, &header_consumed);
        if (ret < 3) {
            /* not enough data yet, or malformed */
            /* check if we have a | to determine malformed vs incomplete */
            /* if we have at least one | and can't parse, it's malformed */
            int bars = 0;
            for (int k = 0; k < clients[i].rlen; k++) {
                if (buf[k] == '|') bars++;
            }
            if (bars >= 3 || clients[i].rlen > 20) {
                /* looks malformed */
                send_err(fd, 0, "malformed header");
                return -1;
            }
            break; /* wait for more data */
        }
        if (bodylen < 0 || bodylen > 99999) {
            send_err(fd, 0, "invalid body length");
            return -1;
        }
        int total_needed = header_consumed + bodylen;
        if (clients[i].rlen < total_needed) {
            break; /* wait for more data */
        }
        /* we have a complete message */
        char msgcopy[BUF_SIZE + 2];
        memcpy(msgcopy, buf, total_needed);
        msgcopy[total_needed] = '\0';
        msgcopy[total_needed + 1] = '\0'; /* for body null-termination safety */

        /* shift buffer */
        int remaining = clients[i].rlen - total_needed;
        memmove(clients[i].rbuf, buf + total_needed, remaining);
        clients[i].rlen = remaining;
        clients[i].rbuf[remaining] = '\0';

        int result = process_message(i, msgcopy);
        if (result < 0) return -1;
    }
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        exit(1);
    }

    /* set up listening socket */
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    int err = getaddrinfo(NULL, argv[1], &hints, &res);
    if (err) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(err));
        exit(1);
    }

    int listenfd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (listenfd < 0) { perror("socket"); exit(1); }

    int opt = 1;
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    if (bind(listenfd, res->ai_addr, res->ai_addrlen) < 0) {
        perror("bind"); exit(1);
    }
    freeaddrinfo(res);

    if (listen(listenfd, 16) < 0) { perror("listen"); exit(1); }

    /* initialize pfds */
    pfds[0].fd = listenfd;
    pfds[0].events = POLLIN;
    nclients = 0;

    for (;;) {
        /* build pfds from clients */
        for (int i = 0; i < nclients; i++) {
            pfds[i + 1].fd = clients[i].fd;
            pfds[i + 1].events = POLLIN;
        }

        int ready = poll(pfds, nclients + 1, -1);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            exit(1);
        }

        /* check for new connections */
        if (pfds[0].revents & POLLIN) {
            struct sockaddr_in caddr;
            socklen_t caddrlen = sizeof(caddr);
            int cfd = accept(listenfd, (struct sockaddr *)&caddr, &caddrlen);
            if (cfd >= 0) {
                if (nclients < MAX_CLIENTS) {
                    clients[nclients].fd = cfd;
                    clients[nclients].named = 0;
                    clients[nclients].name[0] = '\0';
                    clients[nclients].status[0] = '\0';
                    clients[nclients].rlen = 0;
                    nclients++;
                } else {
                    close(cfd); /* server full */
                }
            }
        }

        /* check existing clients */
        for (int i = 0; i < nclients; ) {
            if (pfds[i + 1].revents & (POLLIN | POLLHUP | POLLERR)) {
                int result = handle_client(i);
                if (result < 0) {
                    remove_client(i);
                    /* don't increment i; the slot now holds the next client */
                    continue;
                }
            }
            i++;
        }
    }

    close(listenfd);
    return 0;
}
