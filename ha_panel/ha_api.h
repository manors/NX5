#ifndef HA_API_H
#define HA_API_H

#include <stdbool.h>
#include <stddef.h>

#define HA_HIST_PTS 24
#define HA_MAX_MODES 6

typedef struct {
    char entity_id[80];
    char state[48];
    char unit[24];
    int brightness; /* 0..255, or -1 if absent */
    int position;   /* 0..100 for cover, or -1 if absent */
    bool valid;
} ha_entity_t;

typedef struct {
    char entity_id[80];
    char state[24];
    float current_temp;
    float target_temp;
    float min_temp;
    float max_temp;
    float temp_step;
    char fan_mode[24];
    char fan_modes[HA_MAX_MODES][24];
    int fan_mode_count;
    char hvac_modes[HA_MAX_MODES][16];
    int hvac_mode_count;
    bool valid;
} ha_climate_t;

void ha_api_start(void);
void ha_api_request_refresh(void);
bool ha_api_get_entity(const char *entity_id, ha_entity_t *out);
bool ha_api_get_climate(const char *entity_id, ha_climate_t *out);
bool ha_api_get_history(const char *entity_id, float *pts_out, int max_pts, int *cnt_out);
void ha_api_set_optimistic_state(const char *entity_id, const char *state);
void ha_api_set_cover_optimistic(const char *entity_id, const char *state, int position);
void ha_api_set_climate_optimistic(const char *entity_id, const char *hvac_mode,
                                   float target_temp, const char *fan_mode);
void ha_api_call_service(const char *domain, const char *service,
                         const char *entity_id, const char *extra_json);
void ha_api_test(const char *url, const char *token, const char *lan_ip,
                 bool insecure, char *out, size_t out_len);

#endif
