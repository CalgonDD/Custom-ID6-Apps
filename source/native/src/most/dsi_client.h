/* A small DSYSMOSTServer client, one per process. Callbacks run on the DSI thread. The send and register
 * calls may come from any thread; sends are serialized. most_dsi_bind() must have succeeded first. */
#ifndef MOST_DSI_CLIENT_H
#define MOST_DSI_CLIENT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    void (*connected)(void *u);
    void (*disconnected)(void *u);
    void (*most_client)(void *u, uint32_t client_id, uint16_t device_id);
    void (*registry)(void *u, const uint16_t *pairs, int n_pairs);   /* (device, key) pairs */
    void (*target_up)(void *u, uint16_t device);                     /* informationConnect for our key */
    void (*target_down)(void *u);                                    /* informationDisconnect for our key */
    void (*report)(void *u, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n);
    /* Every readable message record (not transmission status), before any filtering: src, dst, FBlock,
       instance, FktID, OpType, payload. NULL = off. */
    void (*message)(void *u, uint16_t src, uint16_t dst, uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op,
                    const uint8_t *p, size_t n);
} dsi_handlers_t;

enum { MOST_LOG_E = 1, MOST_LOG_W, MOST_LOG_I, MOST_LOG_D, MOST_LOG_T };
void most_log_level(int level);      /* 0, the default, is silent */

int  dsi_client_run(const char *role, const dsi_handlers_t *h, void *u); /* blocks until stopped */
void dsi_client_stop(void);
/* How far this run's start-up got, for "no client id" reports: connected, disconnected, answers, refused, last refused id. */
void dsi_client_counts(unsigned out[5]);
void dsi_client_set_name(const char *name);  /* request 0x0F; at most 31 bytes; default "id6apps" */
void dsi_client_set_target(uint16_t key, uint8_t fblock, uint8_t inst);   /* key = fblock<<8 | inst */
int  dsi_register_target(void);      /* request 0x01 */
int  dsi_unregister_target(void);    /* request 0x05 */
int  dsi_unregister_client(void);    /* request 0x10 */
/* Request 0x02 on the control channel. Needs the target up. */
int  dsi_send_fn(uint8_t fblock, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *payload, size_t n);
/* Request 0x02 to an explicit MOST address. Needs only the MOST client. */
int  dsi_send_to(uint16_t dst, uint8_t fblock, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *payload, size_t n);

/* The guard (owner's findings, 2026-11-20). DSYSMOSTServer request 0xC setCommunicationCtrl can switch MOST
   off, and 0x0, 0x6 and 0xD change the server's device tables: none of those is ever sent. Only the requests
   below are: 0x01 registerDevCtrls, 0x02 processMessage, 0x05 unregisterDevCtrls, 0x0F registerMOSTClientExt,
   0x10 unregister client. 1 when allowed. */
int  dsi_request_allowed(uint32_t id);
/* processMessage is limited to the UDS tunnel (06.F0.050, any op) and, on the Vehicle FBlock 05.00, a Get
   (op 1) of any function or a Set (op 0) of its Notification function 0x001, and on the centre stack 15.0C a Get
   of the memory buttons C02. 1 when allowed. */
int  dsi_message_allowed(uint8_t fblock, uint8_t inst, uint16_t fkt, uint8_t op);

#endif
