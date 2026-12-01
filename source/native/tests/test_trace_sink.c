#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#define ID6_DATA_ROOT "trace"
#define HMI_TRACE_PORT 42865
#define HMI_TRACE_LIMIT 1024
#include "hmi_trace_sink.h"
int main(void) { return hmi_trace_sink(); }
