#define _POSIX_C_SOURCE 200809L

#include "monte_carlo.h"

#include <arpa/inet.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool read_hits(int connection, uint64_t points, uint64_t *hits) {
    FILE *response = fdopen(connection, "r");
    if (response == NULL) {
        perror("fdopen");
        close(connection);
        return false;
    }

    char line[128];
    char *newline = NULL;
    if (fgets(line, sizeof(line), response) != NULL)
        newline = strchr(line, '\n');
    fclose(response);

    if (newline != NULL) {
        *newline = '\0';
        if (strcmp(line, "ERR") == 0) {
            fputs("Server rejected the calculation\n", stderr);
            return false;
        }
        if (strncmp(line, "OK ", 3) == 0 && parse_uint64(line + 3, hits) &&
            *hits <= points)
            return true;
    }

    fputs("Invalid calculation response\n", stderr);
    return false;
}

int main(int argc, char *argv[]) {
    uint64_t port;
    uint64_t points;
    uint64_t seed;
    if (argc != 5 || !parse_uint64(argv[2], &port) || port == 0 ||
        port > UINT16_MAX || !parse_uint64(argv[3], &points) || points == 0 ||
        !parse_uint64(argv[4], &seed) || seed > UINT32_MAX) {
        fprintf(stderr, "Usage: %s <IPv4 address> <port> <points> <seed>\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons((uint16_t)port),
    };
    if (inet_pton(AF_INET, argv[1], &address.sin_addr) != 1) {
        fputs("Invalid IPv4 address\n", stderr);
        return EXIT_FAILURE;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("signal SIGPIPE");
        return EXIT_FAILURE;
    }

    const int connection = socket(AF_INET, SOCK_STREAM, 0);
    if (connection == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }
    if (connect(connection, (const struct sockaddr *)&address,
                sizeof(address)) == -1) {
        perror("connect");
        close(connection);
        return EXIT_FAILURE;
    }
    if (dprintf(connection, "CALC %" PRIu64 " %" PRIu64 "\n", points, seed) ==
        -1) {
        perror("send request");
        close(connection);
        return EXIT_FAILURE;
    }

    uint64_t hits;
    if (!read_hits(connection, points, &hits))
        return EXIT_FAILURE;

    printf("hits=%" PRIu64 " points=%" PRIu64 " estimate=%.9f\n", hits, points,
           (double)hits / (double)points);
    return EXIT_SUCCESS;
}
