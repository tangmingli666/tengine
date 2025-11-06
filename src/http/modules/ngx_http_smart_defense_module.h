/*
 * Copyright (C) Tengine Contributors
 * Smart Traffic Cleaning and Edge Protection Module
 */

#ifndef _NGX_HTTP_SMART_DEFENSE_MODULE_H_INCLUDED_
#define _NGX_HTTP_SMART_DEFENSE_MODULE_H_INCLUDED_

#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

extern ngx_module_t ngx_http_smart_defense_module;

/* Module constants */
#define NGX_HTTP_SMART_DEFENSE_VERSION "1.0"

/* Connection state flags */
#define NGX_HTTP_SMART_DEFENSE_FLAG_ATTACKER 0x01
#define NGX_HTTP_SMART_DEFENSE_FLAG_BANNED 0x02
#define NGX_HTTP_SMART_DEFENSE_FLAG_WHITELIST 0x04

/* Attack types */
typedef enum {
    NGX_HTTP_SMART_DEFENSE_ATTACK_NONE = 0,
    NGX_HTTP_SMART_DEFENSE_ATTACK_DDOS,
    NGX_HTTP_SMART_DEFENSE_ATTACK_CRAWLER,
    NGX_HTTP_SMART_DEFENSE_ATTACK_MALICIOUS
} ngx_http_smart_defense_attack_type_t;

/* Per-IP statistics */
typedef struct {
    u_char                       color;
    u_char                       dummy;
    u_short                      len;
    ngx_queue_t                  queue;
    ngx_msec_t                   last_access;
    ngx_uint_t                   request_count;
    ngx_uint_t                   attack_score;
    ngx_uint_t                   flags;
    ngx_http_smart_defense_attack_type_t last_attack;
    u_char                       data[1]; /* IP address storage */
} ngx_http_smart_defense_node_t;

/* Shared memory context */
typedef struct {
    ngx_rbtree_t                  rbtree;
    ngx_rbtree_node_t             sentinel;
    ngx_queue_t                   queue;
    ngx_uint_t                   total_connections;
    ngx_uint_t                   attack_connections;
} ngx_http_smart_defense_shctx_t;

/* Configuration for a defense zone */
typedef struct {
    ngx_shm_zone_t              *shm_zone;
    ngx_uint_t                   rate;
    ngx_uint_t                   burst;
    ngx_uint_t                   detect_window;
    ngx_uint_t                   ban_duration;
    ngx_uint_t                   attack_threshold;
} ngx_http_smart_defense_zone_t;

/* Module configuration */
typedef struct {
    ngx_array_t                  zones;
    ngx_uint_t                   log_level;
    ngx_uint_t                   status_code;
    ngx_flag_t                   enable;
    ngx_flag_t                   enable_crawler_detect;
    ngx_flag_t                   enable_ddos_detect;
    ngx_str_t                    whitelist;
    ngx_str_t                    blacklist;
} ngx_http_smart_defense_conf_t;

#endif /* _NGX_HTTP_SMART_DEFENSE_MODULE_H_INCLUDED_ */
