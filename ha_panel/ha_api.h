#ifndef HA_API_H
#define HA_API_H

#include <stdbool.h>
#include <stddef.h>

#define HA_HIST_PTS 24

typedef struct {
    char entity_id[80];
    char state[48];
    char unit[24];
    int brightness; /* 0..255, or -1 if absent */
    bool valid;
} ha_entity_t;

void ha_api_start(void);
void ha_api_request_refresh(void);
bool ha_api_get_entity(const char *entity_id, ha_entity_t *out);
bool ha_api_get_history(const char *entity_id, float *pts_out, int max_pts, int *cnt_out);
void ha_api_set_optimistic_state(const char *entity_id, const char *state);
void ha_api_call_service(const char *domain, const char *service,
                         const char *entity_id, const char *extra_json);
void ha_api_test(const char *url, const char *token, const char *lan_ip,
                 bool insecure, char *out, size_t out_len);

#endif
