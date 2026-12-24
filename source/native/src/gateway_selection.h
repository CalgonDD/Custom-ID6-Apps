#ifndef GATEWAY_SELECTION_H
#define GATEWAY_SELECTION_H

#include <string.h>

typedef struct {
    char selected[16];
    char fallback[16];
    char last_good[16];
    int unverified;
} gateway_selection;

static inline void gateway_copy(char destination[16],const char* source) {
    unsigned i=0;
    if (source) while (i<15 && source[i]) { destination[i]=source[i]; ++i; }
    destination[i]=0;
    if (source && source[i]) destination[0]=0; /* never turn an invalid long input into an address */
}

/* As the installer's usableIP (enet.go): any 169.254.x.x but the range's own two. ip in host byte order. */
static inline int gateway_usable(unsigned long ip) {
    return (ip >> 16) == 0xa9feul && ip != 0xa9fe0000ul && ip != 0xa9fefffful;
}

/* Copy before resetting: periodic discovery can pass selected as saved. */
static inline void gateway_select(gateway_selection* choice,const char* saved,const char* discovered) {
    char old[16];
    /* Periodic discovery passes selected, which can still be an unverified,
     * failed advertisement. Keep the original cache/successful endpoint across
     * any number of failed discoveries, rather than promoting that candidate. */
    gateway_copy(old,saved==choice->selected ? choice->last_good : saved);
    memset(choice,0,sizeof *choice);
    strcpy(choice->last_good,old);
    if (discovered && *discovered) {
        gateway_copy(choice->selected,discovered);
        choice->unverified=1;
        if (strcmp(old,choice->selected)) strcpy(choice->fallback,old);
    } else strcpy(choice->selected,old);
}

/* Caller holds the diagnostic lease. Validation reuses the actual connection,
 * never opening a probe connection outside the lease. A successful TCP open
 * validates reachability, not gateway identity or ECU readiness. */
static inline int gateway_open(gateway_selection* choice,void* context,
                              int (*open_address)(void*,const char*),
                              void (*commit)(void*,const char*)) {
    int fd=open_address(context,choice->selected);
    if (fd<0 && choice->fallback[0]) {
        fd=open_address(context,choice->fallback);
        if (fd>=0) {
            strcpy(choice->selected,choice->fallback);
            choice->fallback[0]=0;
            choice->unverified=0;
        }
    }
    if (fd>=0) strcpy(choice->last_good,choice->selected);
    if (fd>=0 && choice->unverified) {
        commit(context,choice->selected);
        choice->unverified=0;
        choice->fallback[0]=0;
    }
    return fd;
}
#endif
